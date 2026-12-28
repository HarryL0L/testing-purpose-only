package io.github.harryl0l.llamachat

import android.app.Application
import android.net.Uri
import android.os.ParcelFileDescriptor
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import io.github.harryl0l.llamachat.data.AppSettings
import io.github.harryl0l.llamachat.data.effectiveThreads
import io.github.harryl0l.llamachat.data.ChatStore
import io.github.harryl0l.llamachat.data.ChatSummary
import io.github.harryl0l.llamachat.data.CpuInfo
import io.github.harryl0l.llamachat.data.GpuDriver
import io.github.harryl0l.llamachat.data.GpuDriverStore
import io.github.harryl0l.llamachat.data.LinkedFolder
import io.github.harryl0l.llamachat.data.LocalModel
import io.github.harryl0l.llamachat.data.ModelPreset
import io.github.harryl0l.llamachat.data.ModelRepository
import io.github.harryl0l.llamachat.data.SavedChat
import io.github.harryl0l.llamachat.data.SavedMedia
import io.github.harryl0l.llamachat.data.SavedMessage
import io.github.harryl0l.llamachat.data.SettingsStore
import io.github.harryl0l.llamachat.engine.CodeTools
import io.github.harryl0l.llamachat.engine.EngineState
import io.github.harryl0l.llamachat.engine.ImageEngine
import io.github.harryl0l.llamachat.data.IMAGE_PRESETS
import io.github.harryl0l.llamachat.data.ImageModelPreset
import io.github.harryl0l.llamachat.data.PromptHelperModel
import io.github.harryl0l.llamachat.engine.LlamaEngine
import io.github.harryl0l.llamachat.engine.ModelSpec
import io.github.harryl0l.llamachat.engine.ProjectorSpec
import io.github.harryl0l.llamachat.engine.RestoredMessage
import io.github.harryl0l.llamachat.media.DecodedMedia
import io.github.harryl0l.llamachat.media.MediaDecoder
import kotlin.math.roundToInt
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

enum class AttachmentKind { Image, Video }

data class Attachment(val uri: Uri, val kind: AttachmentKind)

enum class Role { User, Assistant }

/** An image model "Create image" can use: a downloaded preset or an imported model. */
class ImageModelChoice(
    val id: String,
    val title: String,
    val model: File,
    /** LLM text encoder (diffusion-only models such as Anima), else null */
    val llm: File?,
    val taesd: File?,
    val defaultSteps: Int,
    val maxSteps: Int,
    val defaultCfg: Float,
    val defaultSampler: Int,
    val custom: Boolean,
    val scheduler: Int = -1,
    val sizes: List<Int> = listOf(256, 384, 512),
    val defaultSize: Int = 512,
    /** draws readable short text (FLUX.2 Klein) */
    val rendersText: Boolean = false,
    /** the chat model is unloaded before creating: both don't fit in memory */
    val unloadsChat: Boolean = false,
    /** edits photos (an attached photo is the reference image) */
    val canEdit: Boolean = false,
) {
    /** the size to use: the chosen one if this model offers it, else the model's default */
    fun sizeFor(chosen: Int): Int = if (chosen in sizes) chosen else defaultSize
}

/** Requests like "show me photos of apples" → "apples"; null if it isn't one. */
fun imageSearchQueryOf(text: String): String? {
    val m = Regex(
        """^\s*(?:please\s+|can you\s+|could you\s+)?(?:show|find|search|get|give)(?:\s+me)?\s+""" +
            """(?:some\s+|a few\s+|more\s+|a\s+)?(?:photos?|pictures?|pics|images?)\s+(?:of|for|about|showing)\s+(.+?)[\s.!?]*$""",
        RegexOption.IGNORE_CASE,
    ).find(text) ?: return null
    return m.groupValues[1].trim()
}

/** most commands the model may run for one request from the user */
const val MAX_MODEL_COMMANDS = 8

/** most automatic ShellCheck fix rounds per script */
const val MAX_FIX_ROUNDS = 3

/** crash-guard marker text for image creation on the GPU */
private const val IMAGE_GPU_MARK = "Vulkan (image creation)"

class ChatMessage(
    val id: Long,
    val role: Role,
    text: String,
    attachments: List<Attachment> = emptyList(),
    /** user: what the model saw (text or a default instruction when only media was sent) */
    var prompt: String = text,
    /** user: media as saved with the chat (restorable) */
    var savedMedia: List<SavedMedia> = emptyList(),
    /** part of image creation (prompt or result): shown in the chat, never given to the chat model */
    val imageRequest: Boolean = false,
    /**
     * part of a Google Images look-up (request, card, AI suggestion): shown in the chat, never given
     * to the chat model. An assistant message with a [prompt] is the Google Images card for it.
     */
    val webSearch: Boolean = false,
    /**
     * a developer-tool card (shown like a terminal): 1 = tool output sent to the model (part of the
     * conversation), 2 = information only (never given to the model), 3 = a command the model asked to
     * run, waiting for the user's OK (not given to the model either)
     */
    val tool: Int = 0,
) {
    /** a command the model asked to run (tool 3): 0 = waiting for the user, 1 = ran, 2 = skipped */
    var cmdState by mutableStateOf(0)
    /** 0..1 while an image is being created */
    var progress by mutableStateOf<Float?>(null)
    var text by mutableStateOf(text)          // assistant: raw reply, "<think>…</think>" included
    var attachments by mutableStateOf(attachments)
    var status by mutableStateOf<String?>(null)   // "Reading video…", tokens/s, …
    var streaming by mutableStateOf(false)
    var error by mutableStateOf(false)
    /** image creation: what the engine reported, with elapsed times (not saved with the chat) */
    var log by mutableStateOf<List<String>>(emptyList())
    fun addLog(lines: List<String>) { if (lines.isNotEmpty()) log = (log + lines).takeLast(400) }
}

sealed interface DownloadState {
    /** [verifying]: the download finished and its checksum is being checked */
    data class Running(val progress: Float, val verifying: Boolean = false, val converting: Boolean = false) : DownloadState
    data class Failed(val message: String) : DownloadState
}

class ChatViewModel(app: Application) : AndroidViewModel(app) {
    val engine = LlamaEngine(app)
    val imageEngine = ImageEngine()
    val repo = ModelRepository(app)
    private val store = SettingsStore(app)
    private val chatStore = ChatStore(app)
    private val driverStore = GpuDriverStore(app)

    val settings: StateFlow<AppSettings> = store.settings.stateIn(viewModelScope, SharingStarted.Eagerly, AppSettings())
    val engineState: StateFlow<EngineState> = engine.state

    val messages = mutableStateListOf<ChatMessage>()
    val pendingAttachments = mutableStateListOf<Attachment>()
    /** files (source archives, code, text) to send with the next message, already read */
    val pendingFiles = mutableStateListOf<CodeTools.Upload>()
    var importingFile by mutableStateOf<String?>(null)
        private set
    var input by mutableStateOf("")
    var generating by mutableStateOf(false)
        private set
    var contextUsage by mutableStateOf(0 to 0)
        private set
    var snackbar by mutableStateOf<String?>(null)

    var chats by mutableStateOf<List<ChatSummary>>(emptyList())
        private set
    var currentChatId by mutableStateOf<String?>(null)
        private set

    val downloads = mutableStateMapOf<String, DownloadState>()
    var importProgress by mutableStateOf<Float?>(null)
        private set
    var localModels by mutableStateOf<List<LocalModel>>(emptyList())
        private set
    var linkedFolders by mutableStateOf<List<LinkedFolder>>(emptyList())
        private set

    private var genJob: Job? = null
    private var nextId = 0L

    /** Name of the last used model (offered as a one-tap "Load" when nothing is loaded). */
    var lastModelName by mutableStateOf<String?>(null)
        private set

    /** see checkGpuCrash() */
    private val gpuMarker = File(app.noBackupFilesDir, "gpu_in_use")

    /** What Android recorded about the crash, shown in the GPU card (copyable) */
    var gpuCrashReport by mutableStateOf<String?>(null)

    init {
        viewModelScope.launch {
            refreshChats()
            refreshLocalModels()
            checkGpuCrash() // before any auto-load, so a GPU mode that crashed isn't tried again
            val s = store.current()
            refreshLastModel()
            // only load on start when the user opted in; otherwise wait for "Load"
            if (s.autoLoad) loadLast()
        }
    }

    private suspend fun refreshLastModel() {
        val ref = store.current().modelPath
        lastModelName = withContext(Dispatchers.IO) {
            ref?.takeIf { repo.exists(it) }?.let { repo.displayName(it).removeSuffix(".gguf") }
        }
    }

    /** Loads the last used model (and its projector). */
    fun loadLast() {
        viewModelScope.launch {
            val s = store.current()
            val model = s.modelPath
            val ok = model != null && withContext(Dispatchers.IO) { repo.exists(model) }
            if (!ok) { snackbar = "The last model file is gone. Choose a model."; refreshLastModel(); return@launch }
            val mmproj = s.mmprojPath?.takeIf { withContext(Dispatchers.IO) { repo.exists(it) } }
            load(model!!, mmproj)
        }
    }

    /** Frees the model from memory. The chat stays and is restored when a model is loaded again. */
    fun unload() {
        viewModelScope.launch {
            unloadModel()
            refreshLastModel()
        }
    }

    private suspend fun unloadModel() {
        stop("the chat model was unloaded"); genJob?.join()
        engine.unload()
        markGpuInUse(io.github.harryl0l.llamachat.engine.GPU_CPU)
        imageEngine.unload()
        contextUsage = 0 to 0
    }

    // ---------------------------------------------------------------- GPU crash guard

    /**
     * A GPU driver can crash the whole process (native code; it can't be caught). While a model
     * runs in a GPU mode a marker file exists; if the app's last exit was a crash and the marker
     * is still there, the next start switches back to CPU instead of crashing again.
     */

    private fun markGpuInUse(mode: Int) {
        runCatching {
            if (mode == io.github.harryl0l.llamachat.engine.GPU_CPU) gpuMarker.delete()
            else gpuMarker.writeText(if (mode == io.github.harryl0l.llamachat.engine.GPU_VULKAN) "Vulkan" else "Mali (OpenCL)")
        }
    }

    /** Marks image creation on the GPU (cleared when it ends) for the crash guard. */
    private fun markImageGpu(on: Boolean) {
        runCatching {
            if (on) gpuMarker.writeText(IMAGE_GPU_MARK)
            else if (gpuMarker.exists() && gpuMarker.readText() == IMAGE_GPU_MARK) {
                // a chat model may still be on the GPU: restore its mark
                if (BuildConfig.GPU_EXPERIMENTAL && engine.state.value is EngineState.Ready) markGpuInUse(settings.value.gpuMode)
                else gpuMarker.delete()
            }
        }
    }

    private suspend fun checkGpuCrash() {
        if (!BuildConfig.GPU_EXPERIMENTAL || !gpuMarker.exists()) return
        val mode = runCatching { gpuMarker.readText() }.getOrDefault("the GPU")
        gpuMarker.delete()
        val app = getApplication<Application>()
        val last = runCatching {
            app.getSystemService(android.app.ActivityManager::class.java)
                .getHistoricalProcessExitReasons(null, 0, 1).firstOrNull()
        }.getOrNull() ?: return
        val reasons = mapOf(
            android.app.ApplicationExitInfo.REASON_CRASH_NATIVE to "native crash",
            android.app.ApplicationExitInfo.REASON_CRASH to "crash",
            android.app.ApplicationExitInfo.REASON_ANR to "not responding",
        )
        val reason = reasons[last.reason] ?: return // closed normally: nothing to do
        if (mode == IMAGE_GPU_MARK) store.update { it.copy(imageGpu = false) }
        else store.update { it.copy(gpuMode = io.github.harryl0l.llamachat.engine.GPU_CPU) }
        gpuCrashReport = withContext(Dispatchers.IO) {
            buildString {
                append("Last exit: $reason while running on $mode")
                last.description?.takeIf { it.isNotBlank() }?.let { append(" — ").append(it) }
                append("\nDevice: ${android.os.Build.MANUFACTURER} ${android.os.Build.MODEL}, Android ${android.os.Build.VERSION.RELEASE}")
                // the native crash report (tombstone protobuf): signal, abort message, crashing thread, log tail
                val trace = runCatching { last.traceInputStream?.use { it.readBytes() } }.getOrNull()
                val summary = trace?.let { io.github.harryl0l.llamachat.data.Tombstone.summarize(it) }
                if (summary != null) {
                    append("\n").append(summary)
                } else if (trace != null) {
                    val lines = String(trace, Charsets.ISO_8859_1).split(Regex("[^\\x20-\\x7e]+"))
                        .filter { l ->
                            val x = l.lowercase()
                            l.length >= 6 && (".so" in x || ".cpp:" in x || "signal" in x || "abort" in x || "fault" in x ||
                                "assert" in x || "error" in x || "ggml" in x || "vk_" in x || "vulkan" in x || "failed" in x)
                        }
                        .distinct().take(40)
                    if (lines.isNotEmpty()) append("\n").append(lines.joinToString("\n"))
                }
                // the chat engine's own log up to the crash (written to a file as it runs): the newest
                // of this run's and the previous run's file that is not newer than the crash
                val dir = java.io.File(app.filesDir, "logs")
                val log = listOf(java.io.File(dir, "chat_native.log"), java.io.File(dir, "chat_native.prev.log"))
                    .filter { it.exists() && it.length() > 0 && it.lastModified() <= last.timestamp + 5_000 }
                    .maxByOrNull { it.lastModified() }
                val tail = log?.let { f -> runCatching { f.readLines().takeLast(30) }.getOrNull() }
                if (!tail.isNullOrEmpty() && mode != IMAGE_GPU_MARK) {
                    append("\nChat engine log before the crash:\n").append(tail.joinToString("\n") { it.take(300) })
                }
            }
        }
        snackbar = "The app crashed while using $mode, so it's back on CPU. Details are in Models → GPU."
    }

    // ---------------------------------------------------------------- models

    fun refreshLocalModels() {
        viewModelScope.launch {
            val folders = store.current().linkedFolders
            val (models, infos) = withContext(Dispatchers.IO) {
                repo.localModels(folders) to folders.map { repo.folderInfo(it) }
            }
            localModels = models
            linkedFolders = infos
        }
    }

    /** [model] / [mmproj] are absolute paths or content:// URIs (linked folders, used in place). */
    fun load(model: String, mmproj: String?) {
        viewModelScope.launch { loadNow(model, mmproj) }
    }

    private suspend fun loadNow(model: String, mmproj: String?) {
        run {
            stop("a chat model started loading")
            genJob?.join()
            val s = store.current()
            val resolver = getApplication<Application>().contentResolver
            val open = mutableListOf<ParcelFileDescriptor>()
            try {
                val spec = withContext(Dispatchers.IO) {
                    val name = repo.displayName(model).removeSuffix(".gguf")
                    val projector = mmproj?.let { ref ->
                        if (ref.startsWith("content://")) {
                            val pfd = resolver.openFileDescriptor(Uri.parse(ref), "r")!!.also { open += it }
                            // try in place first; copy just the projector if the path can't be opened
                            ProjectorSpec("/proc/self/fd/${pfd.fd}") { repo.cachedProjector(ref) }
                        } else ProjectorSpec(ref)
                    }
                    if (model.startsWith("content://")) {
                        val pfd = resolver.openFileDescriptor(Uri.parse(model), "r")!!.also { open += it }
                        ModelSpec(name, null, pfd.fd, projector)
                    } else ModelSpec(name, model, -1, projector)
                }
                prepareGpuDriver()
                if (BuildConfig.GPU_EXPERIMENTAL && s.gpuMode != io.github.harryl0l.llamachat.engine.GPU_CPU && !model.startsWith("content://")) {
                    // on the GPU the weights get their own copy in GPU memory (shared with the system):
                    // a model near the free memory makes the driver fail mid-answer
                    val size = java.io.File(model).length() + (mmproj?.takeIf { !it.startsWith("content://") }?.let { java.io.File(it).length() } ?: 0L)
                    val mi = android.app.ActivityManager.MemoryInfo()
                    getApplication<Application>().getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(mi)
                    if (size > mi.availMem * 0.8) {
                        snackbar = "Heads-up: this model needs %.1f GB and %.1f GB is free; on the GPU it may run out of memory. A smaller quantization (e.g. Q4_K_M) is safer."
                            .format(size / 1e9, mi.availMem / 1e9)
                    }
                }
                markGpuInUse(if (BuildConfig.GPU_EXPERIMENTAL) s.gpuMode else io.github.harryl0l.llamachat.engine.GPU_CPU)
                engine.load(
                    spec, s.contextSize, s.effectiveThreads, s.sampling, effectiveSystemPrompt(s), s.thinking, s.repack,
                    gpuMode = if (BuildConfig.GPU_EXPERIMENTAL) s.gpuMode else io.github.harryl0l.llamachat.engine.GPU_CPU,
                )
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Could not open the model file"
            } finally {
                open.forEach { runCatching { it.close() } } // native code keeps its own descriptor
            }
            (engine.state.value as? EngineState.Failed)?.let { snackbar = it.message }
            if (engine.state.value !is EngineState.Ready) markGpuInUse(io.github.harryl0l.llamachat.engine.GPU_CPU)
            // remember the model only once it loaded, so a model that fails (or gets the app killed
            // while loading) is not offered again / auto-loaded on every start
            if (engine.state.value is EngineState.Ready) store.update { it.copy(modelPath = model, mmprojPath = mmproj) }
            if (engine.state.value is EngineState.Ready && messages.isNotEmpty()) restoreIntoEngine()
            contextUsage = engine.contextUsage()
            refreshLastModel()
        }
    }

    fun loadPreset(preset: ModelPreset) {
        val (m, p) = repo.presetFiles(preset)
        load(m.absolutePath, p?.absolutePath)
    }

    fun download(preset: ModelPreset) {
        if (downloads[preset.id] is DownloadState.Running) return
        downloads[preset.id] = DownloadState.Running(0f)
        viewModelScope.launch {
            try {
                repo.download(preset) { p, verifying -> downloads[preset.id] = DownloadState.Running(p, verifying) }
                downloads.remove(preset.id)
                refreshLocalModels()
                snackbar = "${preset.title} downloaded. Tap \"Use this model\" to load it."
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                downloads[preset.id] = DownloadState.Failed(e.message ?: "Download failed")
            }
        }
    }

    // ---------------------------------------------------------------- image creation

    /** composer toggle: the next message creates an image instead of chatting */
    var imageMode by mutableStateOf(false)
    val imageCreationSupported: Boolean get() = imageEngine.available
    val imageGpuSupported: Boolean get() = BuildConfig.GPU_EXPERIMENTAL && imageEngine.gpuAvailable

    fun selectImageModel(preset: ImageModelPreset) = selectImageModel(preset.id)

    /** Selecting another model resets steps / CFG / sampler to that model's defaults. */
    fun selectImageModel(id: String) {
        viewModelScope.launch { store.update { it.copy(imageModel = id, imageSteps = 0, imageCfg = 0f, imageSampler = -1) } }
    }

    /** Downloaded presets and imported models, in the order shown. */
    fun imageModelChoices(): List<ImageModelChoice> {
        return IMAGE_PRESETS.filter { repo.isDownloaded(it) }.map { p ->
            val (m, t) = repo.imageFiles(p)
            ImageModelChoice(
                p.id, p.title, m, repo.imageLlmFile(p), t, p.defaultSteps, p.maxSteps, p.cfgScale, p.sampler, custom = false,
                scheduler = p.scheduler, sizes = p.sizes, defaultSize = p.defaultSize,
                rendersText = p.rendersText, unloadsChat = p.unloadsChat, canEdit = p.canEdit,
            )
        } + repo.customImageModels().map { c ->
            ImageModelChoice(
                c.id, c.title, c.file, null, repo.taesdFile(xl = c.isXl),
                c.defaultSteps, c.maxSteps, c.defaultCfg, c.defaultSampler, custom = true,
                unloadsChat = c.file.length() > 3_500_000_000L,
            )
        }
    }

    fun deleteCustomImageModel(choice: ImageModelChoice) {
        if (!choice.custom) return
        viewModelScope.launch {
            stop("the image model was deleted"); genJob?.join()
            imageEngine.unload()
            choice.model.delete()
            if (store.current().imageModel == choice.id) store.update { it.copy(imageModel = null) }
            imageFilesVersion++
        }
    }

    fun downloadImageModel(preset: ImageModelPreset) {
        val key = "img:" + preset.id
        if (downloads[key] is DownloadState.Running) return
        downloads[key] = DownloadState.Running(0f)
        viewModelScope.launch {
            try {
                repo.download(
                    preset,
                    convert = { input, output, type ->
                        stop("a model was being converted"); genJob?.join() // conversion runs on the image engine's thread
                        imageEngine.convert(input, output, type, settings.value.effectiveThreads)
                    },
                    onConverting = { downloads[key] = DownloadState.Running(1f, converting = true) },
                ) { p, verifying -> downloads[key] = DownloadState.Running(p, verifying) }
                downloads.remove(key)
                imageFilesVersion++
                if (store.current().imageModel == null) selectImageModel(preset)
                snackbar = "${preset.title} downloaded. Turn on \"Create image\" in the chat to use it."
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                downloads[key] = DownloadState.Failed(e.message ?: "Download failed")
            }
        }
    }

    fun deleteImageModel(preset: ImageModelPreset) {
        viewModelScope.launch {
            stop("an image model was deleted"); genJob?.join()
            imageEngine.unload()
            repo.deleteImageModel(preset)
            imageFilesVersion++
            if (store.current().imageModel == preset.id) store.update { it.copy(imageModel = null) }
            downloads.remove("img:" + preset.id)
        }
    }

    /** The image model to use: the selected one if present, else any available one. */
    fun currentImageModel(s: AppSettings = settings.value): ImageModelChoice? {
        val all = imageModelChoices()
        return all.firstOrNull { it.id == s.imageModel } ?: all.firstOrNull()
    }

    /** Whether the selected image model can edit an attached photo (Create image + photo). */
    val canEditPhotos: Boolean get() = currentImageModel()?.canEdit == true

    private fun createImage(prompt: String) {
        val s = settings.value
        val preset = currentImageModel(s)
        if (preset == null) { snackbar = "Download or import an image model first (Models → Image creation)"; return }
        // a photo attached in Create image mode: edit it (models that support it, e.g. FLUX.2 Klein)
        val source = pendingAttachments.firstOrNull { it.kind == AttachmentKind.Image }
        if (source != null && !preset.canEdit) {
            snackbar = "${preset.title} can't edit photos: choose FLUX.2 Klein 4B in Models → Image creation"
            return
        }
        input = ""
        pendingAttachments.clear()
        val chatId = currentChatId ?: System.currentTimeMillis().toString().also { currentChatId = it }
        val userMsg = ChatMessage(nextId++, Role.User, prompt, listOfNotNull(source), imageRequest = true)
        messages += userMsg
        val reply = ChatMessage(nextId++, Role.Assistant, "", imageRequest = true).apply {
            streaming = true
            status = "Loading ${preset.title}…"
            progress = 0f
        }
        messages += reply
        generating = true
        stopReason = null
        val steps = (if (s.imageSteps > 0) s.imageSteps else preset.defaultSteps).coerceIn(1, preset.maxSteps)
        val cfg = if (s.imageCfg > 0f) s.imageCfg else preset.defaultCfg
        val sampler = if (s.imageSampler >= 0) s.imageSampler else preset.defaultSampler
        val size = preset.sizeFor(s.imageSize)
        val seed = kotlin.random.Random.nextLong(0, Int.MAX_VALUE.toLong())

        genJob = viewModelScope.launch {
            val logStart = System.nanoTime()
            var logSeq = imageEngine.logsSince(Long.MAX_VALUE).first
            fun stamp(line: String) = "[%6.1fs] %s".format((System.nanoTime() - logStart) / 1e9, line)
            fun pollLog() {
                val (seq, lines) = imageEngine.logsSince(logSeq)
                logSeq = seq
                reply.addLog(lines.map(::stamp))
            }
            reply.addLog(listOf(stamp(
                "${preset.title} · ${size}×$size · $steps steps · CFG $cfg · seed $seed · ${s.effectiveThreads} threads" +
                    if (BuildConfig.GPU_EXPERIMENTAL && s.imageGpu) " · GPU (Vulkan) requested" else " · CPU",
            )))
            var lastStep = -1L
            val progressJob = launch {
                while (true) {
                    kotlinx.coroutines.delay(300)
                    pollLog()
                    val p = imageEngine.progress() ?: continue
                    if (p.stage == "sampling" && p.done != lastStep && p.total > 0) {
                        lastStep = p.done
                        reply.addLog(listOf(stamp("step ${p.done} of ${p.total} done")))
                    }
                    when (p.stage) {
                        "sampling" -> if (p.total > 0) {
                            reply.status = "Creating… step ${minOf(p.done + 1, p.total)} of ${p.total}"
                            // sampling is most of the work; leave the last 15% for decoding
                            reply.progress = 0.05f + 0.8f * p.done / p.total
                            if (p.done >= p.total) { reply.status = "Finishing…"; reply.progress = 0.9f }
                        }
                        "conditioning", "preparing" -> { reply.status = "Reading the prompt…"; reply.progress = 0.03f }
                    }
                }
            }
            val t0 = System.nanoTime()
            try {
                if (preset.unloadsChat && engine.state.value is EngineState.Ready) {
                    reply.addLog(listOf(stamp("unloading the chat model to make room (it reloads on your next chat message)")))
                    unloadChatForRoom()
                }
                // photo editing: the photo at about the chosen size, and the result in its shape (long
                // side = the chosen size, both sides multiples of 16)
                var outW = size
                var outH = size
                val ref = source?.let { src ->
                    val photo = io.github.harryl0l.llamachat.media.MediaDecoder.decodeImage(getApplication(), src.uri, size * size)
                    val scale = size.toFloat() / maxOf(photo.width, photo.height)
                    outW = ((photo.width * scale / 16f).roundToInt() * 16).coerceAtLeast(64)
                    outH = ((photo.height * scale / 16f).roundToInt() * 16).coerceAtLeast(64)
                    // keep the photo with the chat, like chat attachments
                    val saved = chatStore.saveMedia(chatId, photo)
                    userMsg.savedMedia = listOf(saved)
                    userMsg.attachments = listOf(saved.toAttachment(chatStore.dir(chatId)))
                    reply.addLog(listOf(stamp("editing a ${photo.width}×${photo.height} photo → ${outW}×$outH")))
                    photo
                }
                val gpu = BuildConfig.GPU_EXPERIMENTAL && s.imageGpu
                if (gpu) markImageGpu(true)
                val img = try {
                    imageEngine.generate(
                        preset.model, preset.llm, preset.taesd, s.effectiveThreads, prompt, s.imageNegative, outW, outH,
                        steps, cfg, seed, sampler, preset.scheduler, gpu, ref,
                    )
                } finally {
                    if (gpu) markImageGpu(false)
                }
                pollLog()
                if (gpu && !img.onGpu) {
                    snackbar = "The GPU couldn't load this model, so it ran on the CPU" +
                        (imageEngine.gpuError?.let { ": $it" } ?: "")
                    reply.addLog(listOf(stamp("GPU load failed, used the CPU: ${imageEngine.gpuError ?: "unknown error"}")))
                }
                reply.addLog(listOf(stamp("done on the ${if (img.onGpu) "GPU" else "CPU"}")))
                progressJob.cancel()
                val saved = chatStore.saveMedia(chatId, DecodedMedia.Image(img.rgb, img.width, img.height))
                reply.savedMedia = listOf(saved)
                reply.attachments = listOf(saved.toAttachment(chatStore.dir(chatId)))
                reply.status = "%s · %d×%d · %d step%s · seed %d · %.1f s%s".format(
                    preset.title, img.width, img.height, steps, if (steps == 1) "" else "s", seed, (System.nanoTime() - t0) / 1e9,
                    if (img.onGpu) " · GPU" else "",
                )
            } catch (e: CancellationException) {
                val why = stopReason
                reply.status = if (why != null) "Stopped: $why" else "Stopped"
                reply.addLog(listOf(stamp(if (why != null) "stopped because $why" else "stopped (stop button)")))
            } catch (e: Exception) {
                reply.error = true
                reply.status = null
                reply.text = e.message ?: "Image creation failed"
                pollLog()
                reply.addLog(listOf(stamp("failed: ${reply.text}")))
            } finally {
                progressJob.cancel()
                reply.progress = null
                reply.streaming = false
                generating = false
                withContext(NonCancellable) { runCatching { persistChat() } }
            }
        }
    }

    // ---------------------------------------------------------------- prompt helper

    /** the chat model is rewriting the image prompt */
    var promptHelperBusy by mutableStateOf(false)
        private set

    /** the prompt helper model is downloading: progress 0..1, or null */
    var promptHelperDownload by mutableStateOf<DownloadState?>(null)
        private set

    /** bumped when the prompt helper model is downloaded / deleted, so the UI re-checks */
    var promptHelperVersion by mutableIntStateOf(0)
        private set

    /** the chat model was unloaded to make room (big image model, prompt helper): reload it on the next send */
    private var chatUnloadedForRoom = false

    private suspend fun unloadChatForRoom() {
        engine.unload()
        markGpuInUse(io.github.harryl0l.llamachat.engine.GPU_CPU)
        contextUsage = 0 to 0
        chatUnloadedForRoom = true
    }

    fun downloadPromptHelper() {
        if (promptHelperDownload is DownloadState.Running) return
        promptHelperDownload = DownloadState.Running(0f)
        viewModelScope.launch {
            try {
                repo.downloadPromptHelper { p, verifying -> promptHelperDownload = DownloadState.Running(p, verifying) }
                promptHelperDownload = null
                promptHelperVersion++
                snackbar = "${PromptHelperModel.TITLE} downloaded: \"Improve prompt\" now uses it"
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                promptHelperDownload = DownloadState.Failed(e.message ?: "Download failed")
            }
        }
    }

    fun deletePromptHelper() {
        viewModelScope.launch {
            if (promptHelperBusy) return@launch
            withContext(Dispatchers.IO) { repo.deletePromptHelper() }
            promptHelperDownload = null
            promptHelperVersion++
        }
    }

    /**
     * Rewrites the idea in the input box into a prompt for the current image model.
     *
     * With the small prompt helper model downloaded (LFM3 1.7B), that one does it: loaded on the CPU
     * just for this (about a second), a few seconds to write, unloaded again. A loaded chat model is
     * unloaded for it (only one model fits in the engine) and reloads on the next chat message.
     *
     * Without it, the chat model does it (the loaded one, or the last one used: loaded just for this,
     * then unloaded again so the image model has the memory); the chat's conversation in the engine is
     * restored afterwards.
     *
     * The result replaces the input for the user to check.
     */
    fun improveImagePrompt() {
        val idea = input.trim()
        if (idea.isEmpty()) { snackbar = "Type your image idea first"; return }
        if (promptHelperBusy || generating) return
        viewModelScope.launch {
            val s = store.current()
            val helper = withContext(Dispatchers.IO) { repo.promptHelperFile().takeIf { repo.isPromptHelperDownloaded() } }
            val wasLoaded = engine.state.value is EngineState.Ready
            val model = s.modelPath
            if (helper == null && !wasLoaded && model == null) {
                snackbar = "Download the prompt helper (Models → Image creation) or load a chat model once first"
                return@launch
            }
            promptHelperBusy = true
            // whether the engine holds a model only for this, to unload afterwards
            var temporary = false
            try {
                if (helper != null) {
                    stop("the prompt helper started"); genJob?.join()
                    if (wasLoaded) unloadChatForRoom()
                    temporary = true
                    engine.load(
                        ModelSpec(PromptHelperModel.TITLE, helper.absolutePath, -1, null),
                        2048, s.effectiveThreads, s.sampling, "", false, s.repack,
                        gpuMode = io.github.harryl0l.llamachat.engine.GPU_CPU,
                    )
                    (engine.state.value as? EngineState.Failed)?.let { error(it.message) }
                } else if (!wasLoaded) {
                    imageEngine.unload() // make room: a big chat model and the image model don't fit together
                    loadNow(model!!, null) // no vision projector needed
                    if (engine.state.value !is EngineState.Ready) return@launch
                    temporary = true
                }
                val image = currentImageModel(s)
                val anime = image?.id?.startsWith("anima") == true
                engine.resetChat()
                engine.setThinking(false)
                engine.updateSampling(s.sampling.copy(temperature = 0.6f, maxTokens = 160), promptHelperSystem(anime, image?.rendersText == true))
                val out = StringBuilder()
                engine.generate("Idea: $idea", emptyList()).collect { out.append(it) }
                val text = cleanHelperOutput(out.toString())
                if (text.isEmpty()) snackbar = "The model gave no prompt; try again"
                else { input = text; snackbar = "Prompt rewritten: check it, then create" }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Couldn't rewrite the prompt"
            } finally {
                withContext(NonCancellable) {
                    if (engine.state.value is EngineState.Ready) {
                        engine.updateSampling(s.sampling, effectiveSystemPrompt(s))
                        engine.setThinking(s.thinking)
                        if (!temporary) {
                            engine.resetChat()
                            if (messages.isNotEmpty()) restoreIntoEngine()
                        } else {
                            engine.unload()
                            markGpuInUse(io.github.harryl0l.llamachat.engine.GPU_CPU)
                            contextUsage = 0 to 0
                        }
                    }
                    refreshLastModel()
                    promptHelperBusy = false
                }
            }
        }
    }

    /**
     * The prompt out of the model's reply: small models sometimes still write a thought block, or the
     * prompt, a stray </think> and the prompt again; keep what comes after the last </think>.
     */
    private fun cleanHelperOutput(raw: String): String {
        val noBlocks = raw.replace(Regex("(?s)<think>.*?</think>"), "")
        val after = noBlocks.substringAfterLast("</think>").replace("<think>", "")
        val text = after.ifBlank { noBlocks.substringBefore("</think>").replace("<think>", "") }
        return text.lines().map { it.trim() }.filter { it.isNotEmpty() }
            .joinToString(" ").removePrefix("Prompt:").trim().trim('`').trim().trim('"').trim()
    }

    private fun promptHelperSystem(anime: Boolean, rendersText: Boolean): String = buildString {
        append("You write prompts for an on-device image generator. Rewrite the user's idea as ONE prompt line. ")
        append("Output only the prompt: no explanations, no quotes around it, no labels. ")
        append("Describe only what the idea contains, plus fitting visual details (pose, clothing, setting, light, mood); ")
        append("never add people, animals or objects the idea doesn't mention. ")
        if (anime) {
            append("The model is an anime model trained on tags: write comma-separated English tags and short phrases, ")
            append("most important first, ending with: masterpiece, best quality. Do not write the words tags, booru or anime style. ")
            append("Format example only (do not reuse its content): idea \"a cat sleeping on a windowsill\" -> ")
            append("cat, sleeping, curled up, windowsill, sunlight, sheer curtains, cozy room, soft light, masterpiece, best quality. ")
        } else {
            append("Write a concise English description (subject, details, setting, lighting, style) ending with: ")
            append("highly detailed, sharp focus. ")
        }
        if (rendersText) {
            append("This model can write short text: if the idea asks for text, put it in double quotes, large on one ")
            append("object, e.g. wooden sign with the text \"OPEN\"; don't add text the idea doesn't ask for. ")
        } else {
            append("Image models draw text as garbled shapes, so avoid things that usually carry writing (shop signs, ")
            append("posters, labels, books, screens, packaging) unless the idea asks for them; prefer plain surfaces. ")
            append("If the idea asks for specific text, keep it to at most three words, in double quotes, in capitals, large on ")
            append("one object, e.g. wooden sign with the text \"OPEN\". ")
        }
        append("At most 50 words.")
    }

    /** Imports an image-model file downloaded outside the app. */
    fun importImageModel(uri: Uri) {
        viewModelScope.launch {
            importProgress = 0f
            try {
                val what = repo.importImageFile(uri) { importProgress = it }
                val choice = imageModelChoices().firstOrNull { it.title == what || it.model.name == what }
                if (choice != null && store.current().imageModel == null) selectImageModel(choice.id)
                snackbar = "Imported $what"
                imageFilesVersion++
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Import failed"
            } finally {
                importProgress = null
            }
        }
    }

    /** Copies a downloaded image model into a folder, for the other build of the app to import. */
    fun exportImageModel(preset: ImageModelPreset, treeUri: Uri) {
        if (importProgress != null) return
        viewModelScope.launch {
            importProgress = 0f
            try {
                repo.exportImageModel(preset, treeUri) { importProgress = it }
                snackbar = "${preset.title} exported. In the other app: Models → Image creation → Import from folder."
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Export failed"
            } finally {
                importProgress = null
            }
        }
    }

    /** Imports image models the other build of the app exported into a folder. */
    fun importImageModels(treeUri: Uri) {
        if (importProgress != null) return
        viewModelScope.launch {
            importProgress = 0f
            try {
                val titles = repo.importImageModels(treeUri) { importProgress = it }
                imageFilesVersion++
                snackbar = if (titles.isEmpty()) "Those image models are already here" else "Imported " + titles.joinToString()
                if (titles.isNotEmpty() && store.current().imageModel == null) {
                    IMAGE_PRESETS.firstOrNull { it.title == titles.first() }?.let { selectImageModel(it) }
                }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Import failed"
            } finally {
                importProgress = null
            }
        }
    }

    /** bumped when image model files change, so the UI re-checks what's downloaded */
    var imageFilesVersion by mutableStateOf(0)
        private set

    /** Copies an image file into the phone's gallery (Pictures/LlamaChat). */
    fun saveToGallery(uri: Uri) {
        viewModelScope.launch {
            val app = getApplication<Application>()
            val ok = withContext(Dispatchers.IO) {
                runCatching {
                    val values = android.content.ContentValues().apply {
                        put(android.provider.MediaStore.Images.Media.DISPLAY_NAME, "llamachat_${System.currentTimeMillis()}.jpg")
                        put(android.provider.MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
                        put(android.provider.MediaStore.Images.Media.RELATIVE_PATH, "Pictures/LlamaChat")
                    }
                    val target = app.contentResolver.insert(android.provider.MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)!!
                    app.contentResolver.openOutputStream(target)!!.use { out ->
                        app.contentResolver.openInputStream(uri)!!.use { it.copyTo(out) }
                    }
                }.isSuccess
            }
            snackbar = if (ok) "Saved to Pictures/LlamaChat" else "Could not save the image"
        }
    }

    fun import(uri: Uri) {
        viewModelScope.launch {
            importProgress = 0f
            try {
                repo.import(uri) { importProgress = it }
                refreshLocalModels()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Import failed"
            } finally {
                importProgress = null
            }
        }
    }

    fun linkFolder(uri: Uri) {
        viewModelScope.launch {
            try {
                repo.linkFolder(uri)
                store.update { it.copy(linkedFolders = it.linkedFolders + uri.toString()) }
                refreshLocalModels()
            } catch (e: Exception) {
                snackbar = e.message ?: "Could not link that folder"
            }
        }
    }

    fun unlinkFolder(uri: String) {
        viewModelScope.launch {
            val s = store.current()
            val usesIt = localModels.any { m -> m.folderUri == uri && (m.ref == s.modelPath || m.ref == s.mmprojPath) }
            if (usesIt) unloadModel()
            repo.unlinkFolder(uri)
            store.update {
                it.copy(
                    linkedFolders = it.linkedFolders - uri,
                    modelPath = if (usesIt) null else it.modelPath,
                    mmprojPath = if (usesIt) null else it.mmprojPath,
                )
            }
            refreshLastModel()
            refreshLocalModels()
        }
    }

    /** Deletes a model from app storage (files in linked folders are never deleted). */
    fun deleteModel(model: LocalModel) {
        if (model.inLinkedFolder) return
        viewModelScope.launch {
            val s = settings.value
            if (s.modelPath == model.ref || s.mmprojPath == model.ref) {
                unloadModel()
                store.update { it.copy(modelPath = null, mmprojPath = null) }
            }
            repo.delete(File(model.ref))
            refreshLastModel()
            refreshLocalModels()
        }
    }

    fun updateSettings(reloadNeeded: Boolean, transform: (AppSettings) -> AppSettings) {
        viewModelScope.launch {
            store.update(transform)
            val s = store.current()
            if (reloadNeeded) {
                // apply to the model that is already loaded; never load one on our own
                val m = s.modelPath
                if (m != null && engine.state.value is EngineState.Ready) load(m, s.mmprojPath)
            } else {
                engine.updateSampling(s.sampling, effectiveSystemPrompt(s))
            }
        }
    }

    fun setThinking(enabled: Boolean) {
        viewModelScope.launch {
            store.update { it.copy(thinking = enabled) }
            engine.setThinking(enabled)
        }
    }

    // ---------------------------------------------------------------- benchmark

    data class BenchResult(val threads: Int, val promptTps: Float? = null, val genTps: Float? = null, val imageSec: Float? = null)

    val benchResults = mutableStateListOf<BenchResult>()
    var benchStatus by mutableStateOf<String?>(null)
        private set
    var benchRunning by mutableStateOf(false)
        private set
    private var benchJob: Job? = null

    /** Thread counts worth comparing: around the fast cores, up to all cores (max 8). */
    private fun benchThreadOptions(): List<Int> {
        val total = CpuInfo.totalCores.coerceAtMost(8)
        return (listOf(2, CpuInfo.fastCores, 4, 6, total)).filter { it in 1..total }.distinct().sorted()
    }

    private fun benchRow(threads: Int, f: (BenchResult) -> BenchResult) {
        val i = benchResults.indexOfFirst { it.threads == threads }
        if (i >= 0) benchResults[i] = f(benchResults[i]) else benchResults += f(BenchResult(threads))
    }

    /** Chat model: prompt processing (128 tokens) and generation (32 tokens) per thread count. */
    fun runChatBenchmark() {
        if (engine.state.value !is EngineState.Ready) { snackbar = "Load a chat model first"; return }
        if (benchRunning) return
        benchJob = viewModelScope.launch {
            stop("the chat benchmark started"); genJob?.join()
            benchRunning = true
            try {
                benchStatus = "Warming up…"
                engine.bench(32, 4, CpuInfo.fastCores)
                for (t in benchThreadOptions()) {
                    benchStatus = "Chat model: testing $t threads…"
                    val r = engine.bench(128, 32, t) ?: error("Benchmark failed")
                    benchRow(t) { it.copy(promptTps = r.first, genTps = r.second) }
                }
                val best = benchResults.filter { it.genTps != null }.maxByOrNull { it.genTps!! }
                benchStatus = best?.let { "Fastest replies with ${it.threads} threads" }
            } catch (e: CancellationException) {
                benchStatus = "Stopped"
            } catch (e: Exception) {
                benchStatus = e.message ?: "Benchmark failed"
            } finally {
                // the chat's KV cache was cleared: the next message re-reads the conversation
                withContext(NonCancellable) {
                    engine.setThreads(settings.value.effectiveThreads)
                    contextUsage = engine.contextUsage()
                }
                benchRunning = false
            }
        }
    }

    /** Image model: one small (256×256) image per thread count. */
    fun runImageBenchmark() {
        val model = currentImageModel()
        if (model == null) { snackbar = "Download or import an image model first"; return }
        if (benchRunning) return
        benchJob = viewModelScope.launch {
            stop("the image benchmark started"); genJob?.join()
            benchRunning = true
            try {
                val steps = minOf(2, model.defaultSteps)
                for (t in benchThreadOptions()) {
                    benchStatus = "${model.title}: testing $t threads (256×256, $steps step${if (steps == 1) "" else "s"})…"
                    val gpu = BuildConfig.GPU_EXPERIMENTAL && settings.value.imageGpu
                    if (gpu) markImageGpu(true)
                    imageEngine.preload(model.model, model.llm, model.taesd, t, gpu, 256) // loading isn't part of the timing
                    val t0 = System.nanoTime()
                    imageEngine.generate(
                        model.model, model.llm, model.taesd, t, "a lighthouse on a cliff at sunset", "", 256, 256,
                        steps, model.defaultCfg, 1L, model.defaultSampler, model.scheduler, gpu,
                    )
                    benchRow(t) { it.copy(imageSec = ((System.nanoTime() - t0) / 1e9).toFloat()) }
                }
                val best = benchResults.filter { it.imageSec != null }.minByOrNull { it.imageSec!! }
                benchStatus = best?.let { "Fastest images with ${it.threads} threads" + if (imageEngine.onGpu) " (GPU)" else "" }
            } catch (e: CancellationException) {
                benchStatus = "Stopped"
            } catch (e: Exception) {
                benchStatus = e.message ?: "Benchmark failed"
            } finally {
                markImageGpu(false)
                benchRunning = false
            }
        }
    }

    fun stopBenchmark() {
        imageEngine.cancel()
        benchJob?.cancel()
    }

    fun applyThreads(threads: Int) {
        updateSettings(reloadNeeded = true) { it.copy(threads = threads) }
        snackbar = "Using $threads threads"
    }

    // ---------------------------------------------------------------- GPU (experimental build)

    var gpuDrivers by mutableStateOf<List<GpuDriver>>(emptyList())
        private set

    /** the Vulkan driver chosen in settings differs from the one this process loaded */
    val gpuRestartNeeded: Boolean
        get() = (engine.initializedDriverId != null && engine.initializedDriverId != (settings.value.gpuDriver ?: "")) ||
            (engine.initializedVulkanCompat != null && engine.initializedVulkanCompat != settings.value.vulkanCompat)

    fun refreshGpuDrivers() {
        if (!BuildConfig.GPU_EXPERIMENTAL) return
        viewModelScope.launch { gpuDrivers = driverStore.list() }
    }

    /** Tells the engine which custom driver to load when it initializes (once per process). */
    private suspend fun prepareGpuDriver() {
        if (!BuildConfig.GPU_EXPERIMENTAL) return
        val s = store.current()
        engine.driverForInit = s.gpuDriver?.let { driverStore.get(it) }
        engine.vulkanCompatForInit = s.vulkanCompat
    }

    /** Loads the GPU driver now (without a model) so the GPU can be shown in settings. */
    fun probeGpu() {
        if (!BuildConfig.GPU_EXPERIMENTAL) return
        viewModelScope.launch { prepareGpuDriver(); engine.initialize() }
    }

    fun importGpuDriver(uri: Uri) {
        viewModelScope.launch {
            try {
                val d = driverStore.import(uri)
                refreshGpuDrivers()
                store.update { it.copy(gpuDriver = d.id) }
                snackbar = "Imported ${d.name}. Restart the app to use it."
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                snackbar = e.message ?: "Could not import that driver"
            }
        }
    }

    fun selectGpuDriver(id: String?) {
        viewModelScope.launch { store.update { it.copy(gpuDriver = id) } }
    }

    fun deleteGpuDriver(id: String) {
        viewModelScope.launch {
            if (store.current().gpuDriver == id) store.update { it.copy(gpuDriver = null) }
            driverStore.delete(id)
            refreshGpuDrivers()
        }
    }

    /** A Vulkan driver can only be loaded once per process: restart to apply a new choice. */
    fun restartApp() {
        val app = getApplication<Application>()
        val intent = app.packageManager.getLaunchIntentForPackage(app.packageName) ?: return
        intent.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK or android.content.Intent.FLAG_ACTIVITY_CLEAR_TASK)
        app.startActivity(intent)
        Runtime.getRuntime().exit(0)
    }

    // ---------------------------------------------------------------- chats

    private suspend fun refreshChats() { chats = chatStore.list() }

    fun newChat() {
        viewModelScope.launch { startNewChat() }
    }

    private suspend fun startNewChat() {
        stop("a new chat was started"); genJob?.join()
        messages.clear()
        pendingAttachments.clear()
        pendingFiles.clear()
        codeTools.facts = null
        currentChatId = null
        engine.resetChat()
        contextUsage = engine.contextUsage()
    }

    fun openChat(id: String) {
        if (id == currentChatId) return
        viewModelScope.launch {
            stop("another chat was opened"); genJob?.join()
            val chat = chatStore.load(id)
            if (chat == null) { snackbar = "Could not open that chat"; return@launch }
            messages.clear()
            pendingAttachments.clear()
            pendingFiles.clear()
            codeTools.facts = null
            currentChatId = chat.id
            val dir = chatStore.dir(chat.id)
            chat.messages.forEach { m ->
                val role = if (m.role == "user") Role.User else Role.Assistant
                messages += ChatMessage(
                    id = nextId++,
                    role = role,
                    text = m.text,
                    attachments = m.media.map { it.toAttachment(dir) },
                    prompt = m.prompt,
                    savedMedia = m.media,
                    imageRequest = m.kind == "image",
                    webSearch = m.kind == "websearch",
                    tool = when (m.kind) { "tool" -> 1; "toolinfo" -> 2; "toolcmd" -> 3; else -> 0 },
                ).apply {
                    // a command still waiting when the chat was saved can't be approved any more
                    if (tool == 3) cmdState = m.prompt.toIntOrNull()?.takeIf { it != 0 } ?: 2
                }
            }
            if (engine.state.value is EngineState.Ready) restoreIntoEngine()
        }
    }

    fun deleteChat(id: String) {
        viewModelScope.launch {
            // wait for a running reply to stop (and save) before deleting, or it re-creates the chat
            if (id == currentChatId) startNewChat()
            chatStore.delete(id)
            refreshChats()
        }
    }

    /** Puts the visible conversation into the engine; it is evaluated with the next message. */
    private suspend fun restoreIntoEngine() {
        val id = currentChatId ?: return
        fun answered(m: ChatMessage?) = m != null && m.role == Role.Assistant && !m.error && m.text.isNotEmpty()
        // only complete turns: a user message whose media failed to decode (or that was stopped
        // before any reply) would otherwise come back as an empty / dangling user turn
        // image-creation prompts and results aren't part of the conversation with the chat model
        val chatTurns = messages.filter { !it.imageRequest && !it.webSearch && it.tool != 2 && it.tool != 3 }
        val restored = chatTurns.filterIndexed { i, m ->
            if (m.role == Role.User) answered(chatTurns.getOrNull(i + 1)) else answered(m)
        }.map { m ->
            if (m.role == Role.User) {
                val media = m.savedMedia.mapNotNull { runCatching { chatStore.loadMedia(id, it) }.getOrNull() }
                RestoredMessage("user", m.prompt, media)
            } else RestoredMessage("assistant", m.text)
        }
        engine.restore(restored)
        contextUsage = engine.contextUsage()
    }

    private suspend fun persistChat() {
        val id = currentChatId ?: return
        val firstUser = messages.firstOrNull { it.role == Role.User }
        val title = firstUser?.text?.lineSequence()?.firstOrNull()?.take(60)?.takeIf { it.isNotBlank() }
            ?: when (firstUser?.attachments?.firstOrNull()?.kind) {
                AttachmentKind.Video -> "Video chat"
                AttachmentKind.Image -> "Image chat"
                null -> "New chat"
            }
        chatStore.save(
            SavedChat(
                id = id,
                title = title,
                updated = System.currentTimeMillis(),
                messages = messages.filter { !it.error && !it.streaming }.map { m ->
                    SavedMessage(
                        role = if (m.role == Role.User) "user" else "assistant",
                        text = m.text,
                        prompt = if (m.tool == 3) m.cmdState.toString() else m.prompt,
                        media = m.savedMedia,
                        kind = if (m.imageRequest) "image" else if (m.webSearch) "websearch"
                            else if (m.tool == 1) "tool" else if (m.tool == 2) "toolinfo" else if (m.tool == 3) "toolcmd" else "",
                    )
                },
            )
        )
        refreshChats()
    }

    private fun SavedMedia.toAttachment(dir: File) = Attachment(
        Uri.fromFile(File(dir, thumbnail)),
        if (this is SavedMedia.Video) AttachmentKind.Video else AttachmentKind.Image,
    )

    // ---------------------------------------------------------------- sending

    fun attach(uris: List<Uri>) {
        val resolver = getApplication<Application>().contentResolver
        for (uri in uris) {
            // the composer keys thumbnails by URI: the same file twice would crash the LazyRow
            if (pendingAttachments.any { it.uri == uri }) continue
            val type = resolver.getType(uri) ?: ""
            val kind = if (type.startsWith("video")) AttachmentKind.Video else AttachmentKind.Image
            pendingAttachments += Attachment(uri, kind)
        }
    }

    fun removeAttachment(a: Attachment) { pendingAttachments.remove(a) }

    /** Copies a picked file into the workspace and reads it (a source archive is unpacked and scanned). */
    fun attachFile(uri: Uri) {
        if (importingFile != null) return
        val app = getApplication<Application>()
        val name = runCatching {
            app.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                if (c.moveToFirst()) c.getString(0) else null
            }
        }.getOrNull() ?: uri.lastPathSegment?.substringAfterLast('/') ?: "upload"
        importingFile = name
        viewModelScope.launch {
            try {
                val input = withContext(Dispatchers.IO) { app.contentResolver.openInputStream(uri) } ?: throw java.io.IOException("can't open $name")
                val u = codeTools.importUpload(input, name)
                pendingFiles.removeAll { it.name == u.name }
                pendingFiles += u
            } catch (e: Exception) {
                snackbar = "Couldn't read $name: ${e.message}"
            } finally {
                importingFile = null
            }
        }
    }

    fun removeFile(u: CodeTools.Upload) { pendingFiles.remove(u) }

    /** why the running generation was stopped (shown in its log), null for the stop button */
    private var stopReason: String? = null

    fun stop(reason: String? = null) {
        if (generating) stopReason = reason
        imageEngine.cancel() // a running image generation only notices this, not coroutine cancellation
        genJob?.cancel()
    }

    // ---------------------------------------------------------------- assistant bar

    /** the bar's question is waiting for the model to load */
    var assistantWaiting by mutableStateOf(false)
        private set
    private var assistantJob: Job? = null

    /**
     * Sends [text] from the assistant bar, loading the last model first if none is loaded. With
     * [newChat] it starts a new chat (the open one is saved). Returns false if the app is busy;
     * [onNotSent] runs if it could not be sent after all (no model, stopped while loading).
     */
    fun askFromAssistant(text: String, newChat: Boolean, onNotSent: () -> Unit): Boolean {
        if (generating || assistantWaiting) { snackbar = "Still answering in the app"; return false }
        assistantWaiting = true
        assistantJob = viewModelScope.launch {
            var sent = false
            try {
                if (newChat) {
                    val files = pendingFiles.toList() // picked in the bar: they belong to the new chat
                    startNewChat()
                    pendingFiles += files
                }
                engine.state.first { it !is EngineState.Loading }
                if (engine.state.value !is EngineState.Ready) {
                    val s = store.current()
                    val model = s.modelPath?.takeIf { withContext(Dispatchers.IO) { repo.exists(it) } }
                    if (model == null) { snackbar = "Choose a model in LlamaChat first"; return@launch }
                    val mmproj = s.mmprojPath?.takeIf { withContext(Dispatchers.IO) { repo.exists(it) } }
                    loadNow(model, mmproj)
                    if (engine.state.value !is EngineState.Ready) return@launch // loadNow said why
                    chatUnloadedForRoom = false
                }
                val draft = input
                imageMode = false
                input = text
                send()
                sent = true
                input = draft // what was being typed in the app stays there
            } finally {
                assistantWaiting = false
                if (!sent) onNotSent()
            }
        }
        return true
    }

    fun stopAssistant() {
        assistantJob?.cancel()
        stop()
    }

    // ---------------------------------------------------------------- Google Images card

    /**
     * Shows Google Images for [query] in the chat: Google's own page in a card, which the user
     * browses like a browser tab. The app doesn't read or download anything from it.
     */
    private fun openImageSearch(text: String, query: String) {
        input = ""
        if (currentChatId == null) currentChatId = System.currentTimeMillis().toString()
        messages += ChatMessage(nextId++, Role.User, text, webSearch = true)
        messages += ChatMessage(nextId++, Role.Assistant, "Google Images · $query", prompt = query, webSearch = true)
        viewModelScope.launch { runCatching { persistChat() } }
    }

    /** Whether "Ask AI" can run: a vision model loaded and nothing else running. */
    val canSuggestImage: Boolean
        get() = !generating && (engine.state.value as? EngineState.Ready)?.info?.vision == true

    /** instructions added to the next sent message's prompt (what the model sees, not shown in the chat) */
    private var nextPromptExtra: String? = null

    /**
     * "Ask AI": a normal chat turn with a screenshot of the Google Images page the user is looking at
     * attached; the loaded vision model suggests the best match for [query] (on the phone; nothing is
     * sent anywhere). Question, screenshot and answer stay in the conversation, so the user can ask
     * follow-ups about the page ("why that one?", "describe the second one").
     */
    fun suggestImage(query: String, screenshot: android.graphics.Bitmap) {
        if (generating) return
        if ((engine.state.value as? EngineState.Ready)?.info?.vision != true) {
            snackbar = "Load a chat model with vision to get suggestions"; return
        }
        viewModelScope.launch {
            val file = withContext(Dispatchers.IO) {
                File(getApplication<Application>().cacheDir, "askai").apply { mkdirs() }
                    .resolve("screen_${System.currentTimeMillis()}.jpg")
                    .also { f -> f.outputStream().use { screenshot.compress(android.graphics.Bitmap.CompressFormat.JPEG, 90, it) } }
            }
            input = "Which result is the best picture of \u201c$query\u201d?"
            pendingAttachments.clear()
            pendingAttachments += Attachment(Uri.fromFile(file), AttachmentKind.Image)
            nextPromptExtra =
                "The attached image is a screenshot of Google Images results for \"$query\" that I'm looking at. " +
                    "Look at each result picture and pick the ONE that best shows what I searched for: a real photo, clear " +
                    "and sharp, the subject large and well lit; not a logo, collage, crowd scene, drawing (unless asked), blurry " +
                    "or tiny picture, ad or text graphic. Answer in exactly this form:\n" +
                    "Best: <what the picture shows, 3-8 words> (picture row N, column M) - <why, one short sentence>\n" +
                    "Second: <same form>\n" +
                    "Count rows of result pictures only, from the top; not the search box or tabs."
            send()
        }
    }

    fun send() {
        if (imageMode) {
            val prompt = input.trim()
            if (prompt.isNotEmpty() && !generating) createImage(prompt)
            return
        }
        val files = pendingFiles.toList()
        if (importingFile != null) { snackbar = "Still reading $importingFile…"; return }
        val typed = input.trim()
        val text = typed.ifEmpty {
            when {
                files.isEmpty() -> ""
                files.any { it.facts != null } -> "Write a Termux build.sh for this."
                else -> "Read this and tell me what it does."
            }
        }
        val attachments = pendingAttachments.toList()
        if ((text.isEmpty() && attachments.isEmpty()) || generating) return
        // "show me photos of apples": a Google Images card in the chat (needs no chat model)
        if (attachments.isEmpty() && files.isEmpty()) imageSearchQueryOf(text)?.takeIf { it.isNotBlank() }?.let { q -> openImageSearch(text, q); return }
        val ready = engine.state.value as? EngineState.Ready
        if (ready == null) {
            // unloaded by an image model or the prompt helper: bring it back, then send
            val last = settings.value.modelPath
            if (chatUnloadedForRoom && last != null && engine.state.value !is EngineState.Loading) {
                chatUnloadedForRoom = false
                viewModelScope.launch {
                    loadNow(last, settings.value.mmprojPath)
                    if (engine.state.value is EngineState.Ready) send()
                }
                return
            }
            snackbar = "Load a model first"; return
        }
        if (attachments.isNotEmpty() && !ready.info.vision) {
            snackbar = "This model has no vision projector (mmproj) loaded"
            return
        }

        input = ""
        pendingAttachments.clear()
        pendingFiles.clear()
        val promptExtra = nextPromptExtra
        nextPromptExtra = null
        val toolTurn = nextToolTurn
        nextToolTurn = false
        if (!toolTurn) {
            commandsThisRequest = 0 // a new request from the user: the command budget starts over
            webThisRequest = false
            webDone.clear()
            codeTools.request = text // recipes get checked against the project and version it names
        }
        val chatId = currentChatId ?: System.currentTimeMillis().toString().also { currentChatId = it }
        val shown = if (files.isEmpty()) text else text + "\n" + files.joinToString("\n") { "📎 ${it.name} · ${it.summary}" }
        val user = ChatMessage(nextId++, Role.User, shown, attachments, tool = if (toolTurn) 1 else 0)
        messages += user
        val reply = ChatMessage(nextId++, Role.Assistant, "").apply { streaming = true }
        messages += reply
        generating = true
        stopReason = null

        genJob = viewModelScope.launch {
            val app = getApplication<Application>()
            // live log under the reply: our stages with elapsed times, plus the engine's own messages
            val logStart = System.nanoTime()
            var logSeq = engine.logsSince(Long.MAX_VALUE).first
            fun stamp(line: String) = "[%6.1fs] %s".format((System.nanoTime() - logStart) / 1e9, line)
            fun log(line: String) = reply.addLog(listOf(stamp(line)))
            fun pollLog() {
                val (seq, lines) = engine.logsSince(logSeq)
                logSeq = seq
                reply.addLog(lines.map(::stamp))
            }
            run {
                val s = settings.value
                log("${ready.info.name} · context ${s.contextSize} · ${s.effectiveThreads} threads" +
                    if (BuildConfig.GPU_EXPERIMENTAL) " · " + when (s.gpuMode) {
                        io.github.harryl0l.llamachat.engine.GPU_VULKAN -> "Vulkan"
                        io.github.harryl0l.llamachat.engine.GPU_CPU -> "CPU"
                        else -> "Mali (OpenCL)"
                    } else "")
            }
            try {
                val media = attachments.map { a ->
                    val t0 = System.nanoTime()
                    when (a.kind) {
                        AttachmentKind.Image -> {
                            reply.status = "Looking at the image…"
                            log("decoding the image…")
                            MediaDecoder.decodeImage(
                                app, a.uri,
                                MediaDecoder.IMAGE_QUALITY_PIXELS[settings.value.imageQuality.coerceIn(0, 2)],
                            ).also { m ->
                                if (m is DecodedMedia.Image) log("image ready: ${m.width}×${m.height} in %.1f s".format((System.nanoTime() - t0) / 1e9))
                            }
                        }
                        AttachmentKind.Video -> {
                            reply.status = "Sampling video frames…"
                            log("sampling video frames (hardware decoder)…")
                            val s = settings.value
                            MediaDecoder.decodeVideo(
                                app, a.uri, s.maxVideoFrames,
                                MediaDecoder.VIDEO_QUALITY_PIXELS[s.videoQuality.coerceIn(0, 2)],
                                engine::videoConfig,
                                log = { line -> viewModelScope.launch(Dispatchers.Main) { log(line) } },
                            )
                                .also { v ->
                                    reply.status = "Watching ${v.timestamps.size} frames…"
                                    if (v is DecodedMedia.Video) log("video ready: ${v.timestamps.size} frames, ${v.width}×${v.height}, in %.1f s".format((System.nanoTime() - t0) / 1e9))
                                }
                        }
                    }
                }
                // keep a copy with the chat so it can be reopened later
                val saved = media.map { chatStore.saveMedia(chatId, it) }
                user.savedMedia = saved
                user.attachments = saved.map { it.toAttachment(chatStore.dir(chatId)) }
                user.prompt = text.ifEmpty {
                    if (media.any { it is DecodedMedia.Video }) "Describe this video." else "Describe this image."
                }
                if (files.isNotEmpty()) {
                    reply.status = "Reading ${files.joinToString(", ") { it.name }}…"
                    val read = files.map { codeTools.uploadPrompt(it, text) }
                    user.prompt = (read + text).joinToString("\n\n")
                    log("read ${files.size} uploaded file(s): ${read.sumOf { it.length }} characters for the model")
                }
                if (promptExtra != null) user.prompt = user.prompt + "\n\n" + promptExtra
                persistChat()

                if (media.isEmpty()) reply.status = "Thinking…"
                // show how far prompt processing (vision encoder + prefill) has got
                val what = when {
                    media.any { it is DecodedMedia.Video } -> "Processing video"
                    media.isNotEmpty() -> "Processing image"
                    else -> "Reading"
                }
                log(if (media.isEmpty()) "reading the prompt…" else "reading the prompt and ${media.size} attachment(s) (vision encoder)…")
                var lastPct = -1
                val progressJob = launch {
                    while (true) {
                        kotlinx.coroutines.delay(400)
                        pollLog()
                        val p = engine.promptProgress()
                        if (p >= 0f) {
                            reply.status = "$what… ${(p * 100).toInt()}%"
                            val pct = (p * 100).toInt() / 25 * 25
                            if (pct > lastPct) { lastPct = pct; log("$what: $pct%") }
                        }
                    }
                }
                var tokens = 0
                var start = 0L
                val promptStart = System.nanoTime()
                var promptSec = 0.0
                engine.gpuStats() // reset the counters
                engine.generate(user.prompt, media).onCompletion { progressJob.cancel() }.collect { piece ->
                    if (tokens == 0) {
                        start = System.nanoTime()
                        promptSec = (start - promptStart) / 1e9
                        progressJob.cancel()
                        pollLog()
                        log("first token after %.1f s (prompt%s)".format(promptSec, if (media.isEmpty()) "" else " + media"))
                    }
                    tokens++
                    reply.text += piece
                    if (tokens % 8 == 0) reply.status = tps(tokens, start)
                    if (tokens % 64 == 0) log("$tokens tokens · ${tps(tokens, start)}")
                }
                pollLog()
                if (tokens > 0) log("done: $tokens tokens in %.1f s · %s".format((System.nanoTime() - start) / 1e9, tps(tokens, start)))
                // speed, prompt processing time and (experimental build) GPU work: handy to compare CPU vs GPU
                val gpu = engine.gpuStats()
                reply.status = listOfNotNull(
                    if (tokens > 1) tps(tokens, start) else null,
                    if (promptSec > 0) "prompt %.1f s".format(promptSec) else null,
                    gpu.ifEmpty { null },
                ).joinToString(" · ").ifEmpty { null }
            } catch (e: CancellationException) {
                reply.status = "Stopped"
                log("stopped")
            } catch (e: Exception) {
                reply.error = true
                reply.status = null
                if (reply.text.isEmpty()) reply.text = e.message ?: "Something went wrong"
                pollLog()
                log("failed: ${e.message}")
            } finally {
                reply.streaming = false
                generating = false
                contextUsage = engine.contextUsage()
                log("context: ${contextUsage.first} of ${contextUsage.second} tokens used")
                withContext(NonCancellable) { runCatching { persistChat() } }
            }
            // a finished reply with a shell script: check it with ShellCheck (and have it fixed)
            if (!reply.error && reply.status != "Stopped") afterReply(reply, toolTurn)
        }
    }

    // ---------------------------------------------------------------- developer tools

    val codeTools = io.github.harryl0l.llamachat.engine.CodeTools(app)

    init {
        // the internet tools follow the setting (declared here: codeTools must exist first)
        viewModelScope.launch {
            settings.collect {
                codeTools.webEnabled = it.webAccess && it.modelCommands
                codeTools.searxng = it.searxngUrl
            }
        }
    }

    /** the next send() is tool output for the model (shown as a terminal card) */
    private var nextToolTurn = false
    /** fix rounds so far for the script being checked */
    private var codeRound = 0

    /**
     * ShellCheck on the shell script in [reply] (saved in the workspace as build.sh / script.sh).
     * Problems go back to the model as a terminal card asking for the corrected script, which is
     * checked the same way: up to [MAX_FIX_ROUNDS] rounds. A clean result is a short card that isn't
     * part of the conversation.
     */
    private fun startCodeCheck(reply: ChatMessage, round: Int, written: java.io.File? = null) {
        if (!settings.value.codeCheck || !codeTools.available) return
        val script = if (written != null) "" else io.github.harryl0l.llamachat.engine.CodeTools.extractShell(reply.text) ?: return
        viewModelScope.launch {
            val file = written ?: codeTools.save(io.github.harryl0l.llamachat.engine.CodeTools.fileNameFor(script), script)
            val r = codeTools.check(file)
            terminal += r
            fun info(text: String) {
                messages += ChatMessage(nextId++, Role.User, text, tool = 2)
                viewModelScope.launch { runCatching { persistChat() } }
            }
            when {
                r.timedOut || r.exitCode < 0 -> info("$ ${r.command}\n${r.output.ifEmpty { "ShellCheck didn't finish" }}")
                r.exitCode == 0 -> info("$ ${r.command}\n${r.output.ifBlank { "✓ no problems" }}\n(saved as ${file.name} in the workspace)")
                round >= MAX_FIX_ROUNDS -> {
                    val restored = codeTools.restoreDraft()
                    info("$ ${r.command}\n${r.output}\n\nStill not clean after $MAX_FIX_ROUNDS fix rounds: " +
                        (restored ?: "check these by hand."))
                }
                generating -> {}
                else -> {
                    codeRound = round + 1
                    input = "$ ${r.command}\n${r.output}"
                    nextToolTurn = true
                    nextPromptExtra = "The checks found these problems in your script (saved as ${file.name}). Fix them " +
                        "and reply with the complete corrected script in one code block."
                    send()
                }
            }
        }
    }

    /** the model's commands since the user's last message */
    private var commandsThisRequest = 0
    /** the model read something from the web for this request: its commands always ask first from then on */
    private var webThisRequest = false
    /** web lookups already done for this request */
    private val webDone = mutableSetOf<String>()

    /** What the model is told: the user's system prompt, plus the terminal tools when it may use them. */
    private fun effectiveSystemPrompt(s: AppSettings): String =
        if (!s.modelCommands) s.systemPrompt
        else listOf(s.systemPrompt, io.github.harryl0l.llamachat.engine.CodeTools.toolsPrompt(s.webAccess)).filter { it.isNotBlank() }.joinToString("\n\n")

    /**
     * After a reply: files the model wrote (```file blocks) are saved in the workspace; a command it
     * asked to run (```run block) waits for the user's OK; otherwise a shell script in the reply (or a
     * written .sh file) gets the ShellCheck check.
     */
    private fun afterReply(reply: ChatMessage, toolTurn: Boolean) {
        val s = settings.value
        val round = if (toolTurn) codeRound else 0
        if (!s.modelCommands) { startCodeCheck(reply, round); return }
        viewModelScope.launch {
            val written = io.github.harryl0l.llamachat.engine.CodeTools.extractFiles(reply.text).map { (path, body) ->
                path to codeTools.writeFile(path, body)
            }
            if (written.isNotEmpty()) {
                messages += ChatMessage(nextId++, Role.User, written.joinToString("\n") { (path, f) ->
                    if (f != null) "wrote $path (${f.readLines().size} lines)" else "not written: $path (must be a relative path inside the workspace)"
                }, tool = 2)
            }
            val command = io.github.harryl0l.llamachat.engine.CodeTools.extractCommand(reply.text)
            if (command != null) {
                requestCommand(command)
            } else {
                startCodeCheck(reply, round, written.mapNotNull { it.second }.firstOrNull { it.name.endsWith(".sh") })
            }
            runCatching { persistChat() }
        }
    }

    private fun requestCommand(command: String) {
        if (commandsThisRequest >= MAX_MODEL_COMMANDS) {
            messages += ChatMessage(nextId++, Role.User,
                "The model asked to run another command, but it has used $MAX_MODEL_COMMANDS for this request. " +
                    "Send a message to let it continue.", tool = 2)
            return
        }
        if (io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(command)) {
            // the same lookup twice in one request only repeats what the model already has
            if (!webDone.add(command.trim())) return
        }
        val card = ChatMessage(nextId++, Role.User, command, tool = 3)
        messages += card
        val s = settings.value
        // web requests always ask (the user sees what is sent); after one, so does everything else: a page
        // could have talked the model into a harmful command
        val web = io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(command)
        if (web && !s.webAsk) approveCommand(card)
        else if (s.autoRunCommands && !web && !webThisRequest && !io.github.harryl0l.llamachat.engine.CodeTools.touchesOutside(command)) approveCommand(card)
    }

    /** The user OK'd the model's command: run it, then hand the output back to the model. */
    fun approveCommand(card: ChatMessage) {
        if (card.tool != 3 || card.cmdState != 0 || generating) return
        card.cmdState = 1
        viewModelScope.launch {
            if (io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(card.text)) webThisRequest = true
            val r = codeTools.run(card.text)
            terminal += r
            commandsThisRequest++
            val status = if (r.timedOut) "stopped after the time limit" else "exit code ${r.exitCode}"
            codeRound = 0
            input = "$ ${r.command}\n${r.output.ifEmpty { "(no output)" }}" + if (r.exitCode != 0 || r.timedOut) "\n($status)" else ""
            nextToolTurn = true
            nextPromptExtra = if (io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(card.text))
                "That is the result of your lookup. Nothing was installed or run on the user's phone. Now answer the " +
                    "user's question from it, completely, in this one reply (look up something else only if the answer " +
                    "really needs it)."
            else "That is the output of the command you asked to run ($status). Continue the task: run " +
                "another command if needed, or give your final answer."
            send()
        }
    }

    fun skipCommand(card: ChatMessage) {
        if (card.tool != 3 || card.cmdState != 0) return
        card.cmdState = 2
        viewModelScope.launch { runCatching { persistChat() } }
    }

    /** commands run in the terminal screen (and the automatic checks), newest last */
    val terminal = mutableStateListOf<io.github.harryl0l.llamachat.engine.ToolResult>()
    var terminalBusy by mutableStateOf(false)
        private set

    fun runTerminal(command: String) {
        val cmd = command.trim()
        if (cmd.isEmpty() || terminalBusy) return
        if (cmd == "clear") { terminal.clear(); return }
        viewModelScope.launch {
            terminalBusy = true
            try {
                terminal += codeTools.run(cmd)
            } finally {
                terminalBusy = false
            }
        }
    }

    private fun tps(tokens: Int, start: Long): String {
        val s = (System.nanoTime() - start) / 1e9
        return if (s <= 0) "" else "%.1f tok/s".format(tokens / s)
    }
}
