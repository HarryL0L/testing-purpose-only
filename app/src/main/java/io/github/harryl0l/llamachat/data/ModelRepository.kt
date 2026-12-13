package io.github.harryl0l.llamachat.data

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import android.text.format.Formatter
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/** A ready-made model that can be downloaded from Hugging Face (with its vision projector, if it has one). */
data class ModelPreset(
    val id: String,
    val title: String,
    val summary: String,
    val repo: String,
    /** repository commit the files are pinned to, so they can't change between download attempts */
    val revision: String,
    val modelFile: String,
    /** null for a text-only model */
    val mmprojFile: String?,
    val modelSize: Long,
    val mmprojSize: Long,
    /** SHA-256 of the files (Hugging Face LFS ids), checked after every download */
    val modelSha256: String,
    val mmprojSha256: String,
) {
    val vision: Boolean get() = mmprojFile != null
    val sizeBytes: Long get() = modelSize + mmprojSize
    fun url(file: String) = "https://huggingface.co/$repo/resolve/$revision/$file?download=true"
}

val MODEL_PRESETS = listOf(
    ModelPreset(
        "mellum2.1-12b", "Mellum 2.1 12B",
        "Best for coding, Termux recipes and web lookups: the model the app's tools were tested with. " +
            "12B, but only 2.5B work per word, so it runs like a small model. Text only. Needs ~8 GB RAM " +
            "(close other apps; use context 8192).",
        "bartowski/Mellum2.1-12B-A2.5B-Instruct-GGUF", "cb1e1bfdce9d7d92d2604f6fd639004d10c84419",
        "Mellum2.1-12B-A2.5B-Instruct-Q3_K_S.gguf", null,
        6_052_704_608L, 0L,
        "bdadb600e0b3cbf6a579e9b371f9e36d32358ab3040a519e0e7b79e92b0cb199",
        "",
    ),
    ModelPreset(
        "smolvlm2-500m", "SmolVLM2 500M Video",
        "Tiny and fast. Trained for video. Good first try on any phone.",
        "ggml-org/SmolVLM2-500M-Video-Instruct-GGUF", "ccd7aae53bcb1997355c2f094959e72b3642ce17",
        "SmolVLM2-500M-Video-Instruct-Q8_0.gguf", "mmproj-SmolVLM2-500M-Video-Instruct-Q8_0.gguf",
        436_808_704L, 108_785_184L,
        "6f67b8036b2469fcd71728702720c6b51aebd759b78137a8120733b4d66438bc",
        "921dc7e259f308e5b027111fa185efcbf33db13f6e35749ddf7f5cdb60ef520b",
    ),
    ModelPreset(
        "qwen3-vl-2b", "Qwen3-VL 2B",
        "Strong image & video understanding with timestamps. Needs ~4 GB RAM.",
        "ggml-org/Qwen3-VL-2B-Instruct-GGUF", "ea6a11058182570be6436b9a2e4ee7f7b49f908d",
        "Qwen3-VL-2B-Instruct-Q8_0.gguf", "mmproj-Qwen3-VL-2B-Instruct-Q8_0.gguf",
        1_834_427_296L, 445_053_056L,
        "b7802e29f71a9e5b5e3f83f613df898a2204342dcea71a231ea501d481813c39",
        "69066c8f279ec85ff48ab4059f6ebba0d2932ca57667f2bbdac7d9805bca9e7b",
    ),
    ModelPreset(
        "qwen2.5-vl-3b", "Qwen2.5-VL 3B",
        "Great at documents, charts and OCR. Needs ~5 GB RAM.",
        "ggml-org/Qwen2.5-VL-3B-Instruct-GGUF", "5037fcf163dd95d1e41d1974465f0898ed108ca2",
        "Qwen2.5-VL-3B-Instruct-Q4_K_M.gguf", "mmproj-Qwen2.5-VL-3B-Instruct-Q8_0.gguf",
        1_929_901_056L, 844_757_728L,
        "d02fe9b69ad8cadbbd228e387667af66612c44bed29ffc8eb1e7caf9ac486c12",
        "980c9b2f78c04e6cff93d277ada09e768394f112d75db3b4e9dea8a69f9fb904",
    ),
    ModelPreset(
        "gemma-3-4b", "Gemma 3 4B",
        "Best general chat quality of the bunch. Needs ~6 GB RAM.",
        "ggml-org/gemma-3-4b-it-GGUF", "d0976223747697cb51e056d85c532013931fe52e",
        "gemma-3-4b-it-Q4_K_M.gguf", "mmproj-model-f16.gguf",
        2_489_757_856L, 851_251_104L,
        "882e8d2db44dc554fb0ea5077cb7e4bc49e7342a1f0da57901c0802ea21a0863",
        "8c0fb064b019a6972856aaae2c7e4792858af3ca4561be2dbf649123ba6c40cb",
    ),
)

/**
 * A GGUF the app can load. [ref] is an absolute path (app storage) or a content:// URI of a file
 * in a folder the user linked (used in place, never copied or deleted by the app).
 */
/** A text-to-image model for stable-diffusion.cpp. */
data class ImageModelPreset(
    val id: String,
    val title: String,
    val summary: String,
    val url: String,
    val file: String,
    val sizeBytes: Long,
    val defaultSteps: Int,
    val maxSteps: Int,
    val cfgScale: Float,
    /** small replacement decoder (TAESD): ~10x faster final decoding, near identical images */
    val taesd: TaesdFile? = null,
    val sha256: String = "",
    /** stable-diffusion.cpp sample_method_t (see SAMPLERS) */
    val sampler: Int = SAMPLER_EULER_A,
    /** stable-diffusion.cpp scheduler_t, -1 = the model's default */
    val scheduler: Int = -1,
    /**
     * >= 0: [url] is the original (e.g. bf16) file, downloaded as [sourceFile] and quantized on the
     * device to this sd_type_t, saved as [file]. Lets the app use the publisher's own file instead
     * of a third-party quantization.
     */
    val convertType: Int = -1,
    val sourceFile: String = "",
    /** LLM text encoder, for diffusion-only models (then [file] is just the diffusion model) */
    val llm: ModelSource? = null,
    /** image sizes offered (square), and the default */
    val sizes: List<Int> = listOf(256, 384, 512),
    val defaultSize: Int = 512,
    /** draws readable short text (the prompt helper then doesn't steer away from signs and labels) */
    val rendersText: Boolean = false,
    /** big enough that the chat model is unloaded before creating (both don't fit in memory) */
    val unloadsChat: Boolean = false,
    /** edits photos: an attached photo is used as the reference image ("make the jacket red") */
    val canEdit: Boolean = false,
)

/** An extra model file; with [convertType] >= 0 it's downloaded as [sourceFile] and quantized on the device. */
data class ModelSource(
    val url: String, val file: String, val sizeBytes: Long, val sha256: String,
    val convertType: Int = -1, val sourceFile: String = "",
)

const val SD_TYPE_Q8_0 = 8
const val SD_TYPE_Q5_K = 13
const val SCHEDULER_SGM_UNIFORM = 5

data class TaesdFile(val url: String, val file: String, val sizeBytes: Long, val sha256: String)

private val TAESD = TaesdFile(
    "https://huggingface.co/madebyollin/taesd/resolve/614f76814bbe30edbe2e627ace1c2234c81a2c0e/diffusion_pytorch_model.safetensors?download=true",
    "taesd.safetensors", 9_793_292L, "db169d69145ec4ff064e49d99c95fa05d3eb04ee453de35824a6d0f325513549",
)

/** TAESD for SDXL models (different latent space; the SD 1.x/2.x TAESD gives garbage with SDXL) */
private val TAESDXL = TaesdFile(
    "https://huggingface.co/madebyollin/taesdxl/resolve/b20258aaef75ef61e659c1e0f14f251cf0ad153e/diffusion_pytorch_model.safetensors?download=true",
    "taesdxl.safetensors", 9_793_292L, "ff4824aca94dd6111e0340fa749347fb74101060d9712cb5ef1ca8f1cf17502f",
)

/** TAEHV decoder for the Wan 2.1 / Qwen-Image VAE (used by Anima) */
private val TAEW2_1 = TaesdFile(
    "https://raw.githubusercontent.com/madebyollin/taehv/9055eee0391548d1787938d040a161cbe396bf98/safetensors/taew2_1.safetensors",
    "taew2_1.safetensors", 22_642_902L, "04766eac0221b5390b985ae3fdcca652cbb4b1e8b82b28ea7ff89dfad1b1a93f",
)

/** TAEF2: tiny decoder for the FLUX.2 VAE (FLUX.2 Klein) */
private val TAEF2 = TaesdFile(
    "https://huggingface.co/madebyollin/taef2/resolve/bd244ebfe4398c84fbf312a2f1c868c676b500e3/taef2.safetensors?download=true",
    "taef2.safetensors", 10_723_524L, "701d31c0ecbef3b609fe236e2e3a65ffb17f3a94237acdd771e8ea3194df557a",
)

val IMAGE_PRESETS = listOf(
    ImageModelPreset(
        "sdxs-512", "SDXS-512",
        "Tiny one-step model. Fastest (about 6 s on a desktop CPU, several times that on a phone); simpler images.",
        "https://huggingface.co/concedo/sdxs-512-tinySDdistilled-GGUF/resolve/3144d898d61492f8382ffcabec055733fc5b2a0e/sdxs-512-tinySDdistilled_Q8_0.gguf?download=true",
        "sdxs-512-tinySDdistilled_Q8_0.gguf", 682_847_200L,
        defaultSteps = 1, maxSteps = 2, cfgScale = 1.0f,
        sha256 = "409ab23582ee074c6b9d5395784fc0741b0599fb9d138686c69087c71678eb6a",
    ),
    ImageModelPreset(
        "sd-turbo", "SD-Turbo",
        "Better images in 1–4 steps (about 15 s for 2 steps on a desktop CPU). Uses the TAESD fast decoder.",
        "https://huggingface.co/Green-Sky/SD-Turbo-GGUF/resolve/19a31586d02d64a73b4419bc193b3ecfaf38e1f0/sd_turbo-f16-q8_0.gguf?download=true",
        "sd_turbo-f16-q8_0.gguf", 2_023_745_376L,
        defaultSteps = 2, maxSteps = 4, cfgScale = 1.0f, taesd = TAESD,
        sha256 = "d50be7655f0a554cf8041c145d88b210bd5f3c545423119dee62ae08cae51580",
    ),
    ImageModelPreset(
        "dreamshaper-8-lcm", "DreamShaper 8 LCM",
        "Best faces and people of the presets (SD 1.5 fine-tune, LCM sampler, 6 steps; about 45 s on a desktop " +
            "CPU). Official file from the author (Lykon). Uses the TAESD fast decoder.",
        "https://huggingface.co/Lykon/dreamshaper-8-lcm/resolve/4645d8bc6a8e6b106d21606d63e8460cdad4f1a6/DreamShaper8_LCM.safetensors?download=true",
        "DreamShaper8_LCM.safetensors", 2_133_804_992L,
        defaultSteps = 6, maxSteps = 12, cfgScale = 1.0f, taesd = TAESD,
        sha256 = "a4f3e1526c5dc4fcbe342f5c410d83ae202c7a415fcefcbb92e0f93fcd0a87c3",
        sampler = SAMPLER_LCM,
    ),
    ImageModelPreset(
        "sdxl-turbo", "SDXL-Turbo",
        "SD-Turbo's big brother: better anatomy, detail and prompt following (about 30 s for 2 steps on a desktop " +
            "CPU, ~2× SD-Turbo). Needs ~4.5 GB RAM " +
            "(the chat model is unloaded first). Uses the TAESDXL fast decoder. Non-commercial license.",
        "https://huggingface.co/OlegSkutte/sdxl-turbo-GGUF/resolve/62a28b8b2c3cb4bf76d9aad45a5b798047dc786c/sd_xl_turbo_1.0.q8_0.gguf?download=true",
        "sd_xl_turbo_1.0.q8_0.gguf", 4_098_988_672L,
        defaultSteps = 2, maxSteps = 4, cfgScale = 1.0f, taesd = TAESDXL,
        sha256 = "f5659e6cdad699b1432870cc9fe811359e45c8a331687be505d0ba05c8364720",
        unloadsChat = true,
    ),
    ImageModelPreset(
        "anima-turbo", "Anima Turbo (anime)",
        "Best quality of the presets, anime style only. 768 px recommended (about 2 min on a desktop CPU, " +
            "probably 4–6 min on a phone). Official files from circlestone-labs (5.4 GB download), converted on " +
            "this phone once to 2.1 GB. Needs ~3 GB RAM. Non-commercial license.",
        "https://huggingface.co/circlestone-labs/Anima/resolve/f973fc41ec7545364ac9776c2440285f43ff2a30/split_files/diffusion_models/anima-turbo-v1.1.safetensors?download=true",
        "anima-turbo-v1.1-q5_k.gguf", 4_182_230_656L,
        defaultSteps = 6, maxSteps = 12, cfgScale = 1.0f, taesd = TAEW2_1,
        sha256 = "fba11953276b57edf59d1dc4f1857ac05aa079c56f982b4d7c20298d57d3f7eb",
        sampler = SAMPLER_EULER, scheduler = SCHEDULER_SGM_UNIFORM,
        convertType = SD_TYPE_Q5_K, sourceFile = "anima-turbo-v1.1.safetensors",
        llm = ModelSource(
            "https://huggingface.co/circlestone-labs/Anima/resolve/f973fc41ec7545364ac9776c2440285f43ff2a30/split_files/text_encoders/qwen_3_06b_base.safetensors?download=true",
            "qwen_3_06b_base-q8_0.gguf", 1_192_135_096L,
            "cd2a512003e2f9f3cd3c32a9c3573f820bb28c940f73c57b1ddaa983d9223eba",
            convertType = SD_TYPE_Q8_0, sourceFile = "qwen_3_06b_base.safetensors",
        ),
        sizes = listOf(512, 768, 1024), defaultSize = 768,
    ),
    ImageModelPreset(
        "flux2-klein-4b", "FLUX.2 Klein 4B",
        "Best all-round quality: realistic or any style, good hands and detail, follows long prompts, and writes " +
            "short text correctly (signs, labels). 4 steps; about 3x Anima's time per step, so 512 px is the " +
            "practical size on a phone (768 for keepers). Also edits photos: attach one in Create image and describe the change. Q4_0 files from the stable-diffusion.cpp author + " +
            "Qwen3-4B text encoder (4.9 GB). Needs ~5.5 GB RAM: the chat model is unloaded first. Apache 2.0.",
        "https://huggingface.co/leejet/FLUX.2-klein-4B-GGUF/resolve/3b1f5a9dc3abb32238b053aeb3d823c30afdacbd/flux-2-klein-4b-Q4_0.gguf?download=true",
        "flux-2-klein-4b-Q4_0.gguf", 2_460_378_560L,
        defaultSteps = 4, maxSteps = 8, cfgScale = 1.0f, taesd = TAEF2,
        sha256 = "d1023499ef3f2f82ff7c50e6778495195c1b6cc34835741778868428111f9ff4",
        sampler = SAMPLER_EULER,
        llm = ModelSource(
            "https://huggingface.co/unsloth/Qwen3-4B-GGUF/resolve/22c9fc8a8c7700b76a1789366280a6a5a1ad1120/Qwen3-4B-Q4_0.gguf?download=true",
            "Qwen3-4B-Q4_0.gguf", 2_375_773_472L,
            "92f4a83cdfe691b216a949f915e47f35f0ed85b833aa03490c719160ac5cdf7a",
        ),
        sizes = listOf(512, 768, 1024), defaultSize = 512,
        rendersText = true, unloadsChat = true, canEdit = true,
    ),
)

/**
 * Small text model that rewrites image ideas into prompts (the prompt helper), so the big chat model
 * isn't needed for it: ~1 GB, a couple of seconds per prompt. Text only; thinking is turned off.
 */
object PromptHelperModel {
    const val TITLE = "LFM3 1.7B"
    const val URL = "https://huggingface.co/LiquidAI/LFM3-1.7B-GGUF/resolve/cd0c74c575b5c416f3011b5b4c298077f26ca8c2/LFM3-1.7B-QAD-Q4_0.gguf?download=true"
    const val FILE = "LFM3-1.7B-QAD-Q4_0.gguf"
    const val SIZE = 1_049_615_680L
    const val SHA256 = "43a7d09a0e9cba91b63eb7052488b9564569bddfd65754d2e426465e572a7452"
}

/** The fast decoders the app knows, by the file name they're stored under. */
val TAESD_FILES = listOf(TAESD, TAESDXL)

val CUSTOM_IMAGE_EXTENSIONS = setOf("gguf", "safetensors", "ckpt")

/**
 * An image model the user imported. Sampling defaults are guessed from the file name:
 * LCM models need the LCM sampler and few steps; Turbo/Lightning models few steps without CFG.
 */
class CustomImageModel(val file: File) {
    val id: String get() = "custom:" + file.name
    val title: String get() = file.nameWithoutExtension
    private val lower = file.name.lowercase()
    val isLcm: Boolean get() = "lcm" in lower
    val isFewStep: Boolean get() = isLcm || "turbo" in lower || "lightning" in lower || "hyper" in lower
    /** SDXL-type models need a different tiny decoder (TAESDXL), so TAESD is only used for SD 1.x/2.x */
    val isXl: Boolean get() = "xl" in lower || "pony" in lower || "illustrious" in lower
    val defaultSteps: Int get() = when { isLcm -> 6; isFewStep -> 4; else -> 20 }
    val maxSteps: Int get() = if (isFewStep) 12 else 50
    // CFG 1 skips the second (negative-prompt) pass: half the time, nearly the same images for LCM/turbo
    val defaultCfg: Float get() = if (isFewStep) 1.0f else 7.0f
    val defaultSampler: Int get() = if (isLcm) SAMPLER_LCM else SAMPLER_EULER_A
}

// stable-diffusion.cpp sample_method_t values
const val SAMPLER_EULER = 0
const val SAMPLER_EULER_A = 1
const val SAMPLER_DPMPP2M = 5
const val SAMPLER_LCM = 9
val SAMPLERS = listOf(SAMPLER_EULER_A to "Euler A", SAMPLER_LCM to "LCM", SAMPLER_DPMPP2M to "DPM++ 2M")

data class LocalModel(
    val ref: String,
    val name: String,
    val size: Long,
    val isProjector: Boolean,
    val folder: String? = null, // display name of the linked folder, null for app storage
    val folderUri: String? = null,
) {
    val inLinkedFolder: Boolean get() = folder != null
}

data class LinkedFolder(val uri: String, val name: String)

private fun isProjectorName(name: String) = name.contains("mmproj", ignoreCase = true)

/** Known image-creation model files (stable-diffusion.cpp), which llama.cpp can't load. */
private fun isImageModelName(name: String) = IMAGE_PRESETS.any { it.file.equals(name, ignoreCase = true) }


class ModelRepository(private val context: Context) {
    val modelsDir: File = File(context.getExternalFilesDir(null) ?: context.filesDir, "models").apply { mkdirs() }

    fun presetDir(preset: ModelPreset) = File(modelsDir, preset.id)

    fun isDownloaded(preset: ModelPreset): Boolean =
        isVerified(File(presetDir(preset), preset.modelFile), preset.modelSize, preset.modelSha256) &&
            (preset.mmprojFile == null || isVerified(File(presetDir(preset), preset.mmprojFile), preset.mmprojSize, preset.mmprojSha256))

    /**
     * A file counts as downloaded only with the right size *and* a marker saying its checksum was
     * verified. Files from older app versions (no marker) get checked again on the next Download
     * tap: kept if intact, downloaded again if corrupted.
     */
    private fun isVerified(file: File, size: Long, sha256: String): Boolean =
        file.length() == size && (sha256.isEmpty() || runCatching { markerOf(file).readText().trim() == sha256 }.getOrDefault(false))

    private fun markerOf(file: File) = Downloader.markerOf(file)
    private val downloader = Downloader()
    private suspend fun downloadFile(
        url: String, target: File, expectedSize: Long, sha256: String,
        onBytes: (Long) -> Unit, onVerify: (Float) -> Unit,
    ) = downloader.download(url, target, expectedSize, sha256, onBytes, onVerify)
    private suspend fun sha256Of(file: File, onProgress: (Float) -> Unit) = Downloader.sha256Of(file, onProgress)

    fun presetFiles(preset: ModelPreset): Pair<File, File?> =
        File(presetDir(preset), preset.modelFile) to preset.mmprojFile?.let { File(presetDir(preset), it) }

    /** GGUFs in app storage plus those found in the linked folders. */
    fun localModels(folders: Set<String>): List<LocalModel> {
        // image-creation models live under models/image and are used by "Create image", not by
        // llama.cpp: never list them as chat models (loading one fails with "not a valid GGUF")
        val imageRoot = File(modelsDir, "image")
        val own = modelsDir.walkTopDown()
            .onEnter { it != imageRoot }
            .filter { it.isFile && it.extension.equals("gguf", ignoreCase = true) && !isImageModelName(it.name) }
            .map { LocalModel(it.absolutePath, it.name, it.length(), isProjectorName(it.name)) }
            .toList()
        val linked = folders.flatMap { uri -> runCatching { scanFolder(Uri.parse(uri)) }.getOrDefault(emptyList()) }
        return (own + linked).sortedWith(compareBy({ it.folder ?: "" }, { it.name.lowercase() }))
    }

    fun folderInfo(uri: String): LinkedFolder {
        val tree = Uri.parse(uri)
        val docUri = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree))
        val name = runCatching {
            context.contentResolver.query(docUri, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME), null, null, null)
                ?.use { c -> if (c.moveToFirst()) c.getString(0) else null }
        }.getOrNull() ?: tree.lastPathSegment ?: "Folder"
        return LinkedFolder(uri, name)
    }

    /** Keeps read access to a folder the user picked (survives restarts). */
    fun linkFolder(uri: Uri) {
        context.contentResolver.takePersistableUriPermission(uri, android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }

    fun unlinkFolder(uri: String) {
        runCatching {
            context.contentResolver.releasePersistableUriPermission(
                Uri.parse(uri), android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    }

    /** Lists .gguf files in a linked folder (and its sub-folders, two levels deep). */
    private fun scanFolder(tree: Uri): List<LocalModel> {
        val folderName = folderInfo(tree.toString()).name
        val out = mutableListOf<LocalModel>()
        fun walk(docId: String, depth: Int) {
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId)
            context.contentResolver.query(
                children,
                arrayOf(
                    DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                    DocumentsContract.Document.COLUMN_SIZE,
                    DocumentsContract.Document.COLUMN_MIME_TYPE,
                ),
                null, null, null,
            )?.use { c ->
                while (c.moveToNext()) {
                    val id = c.getString(0)
                    val name = c.getString(1) ?: continue
                    val mime = c.getString(3)
                    if (mime == DocumentsContract.Document.MIME_TYPE_DIR) {
                        if (depth < 2) walk(id, depth + 1)
                    } else if (name.endsWith(".gguf", ignoreCase = true) && !isImageModelName(name)) {
                        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, id)
                        out += LocalModel(uri.toString(), name, c.getLong(2), isProjectorName(name), folderName, tree.toString())
                    }
                }
            }
        }
        walk(DocumentsContract.getTreeDocumentId(tree), 0)
        return out
    }

    fun displayName(ref: String): String =
        if (ref.startsWith("content://")) {
            runCatching {
                context.contentResolver.query(Uri.parse(ref), arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
                    ?.use { c -> if (c.moveToFirst()) c.getString(0) else null }
            }.getOrNull() ?: "model.gguf"
        } else File(ref).name

    fun exists(ref: String): Boolean =
        if (ref.startsWith("content://")) {
            runCatching { context.contentResolver.openFileDescriptor(Uri.parse(ref), "r")?.close(); true }.getOrDefault(false)
        } else File(ref).exists()

    /**
     * The mmproj loader needs a path. For a linked-folder file this copies just the projector
     * (much smaller than the model) into app storage, once.
     */
    suspend fun cachedProjector(ref: String): String = withContext(Dispatchers.IO) {
        val uri = Uri.parse(ref)
        val name = displayName(ref)
        var size = -1L
        context.contentResolver.query(uri, arrayOf(OpenableColumns.SIZE), null, null, null)?.use { c ->
            if (c.moveToFirst()) size = c.getLong(0)
        }
        val dir = File(context.noBackupFilesDir, "projector-cache").apply { mkdirs() }
        val target = File(dir, name)
        if (target.exists() && target.length() == size) return@withContext target.absolutePath
        dir.listFiles()?.forEach { it.delete() } // keep only one cached projector
        val part = File(dir, "$name.part")
        context.contentResolver.openInputStream(uri)!!.use { input -> part.outputStream().use { input.copyTo(it, 1 shl 16) } }
        check(part.renameTo(target)) { "Could not cache $name" }
        target.absolutePath
    }

    /** Downloads both files of a preset. Resumes partial downloads. [onProgress] gets 0..1. */
    /** Downloads both files of a preset (resumable, verified). [onProgress]: 0..1, verifying. */
    suspend fun download(preset: ModelPreset, onProgress: (Float, Boolean) -> Unit) = withContext(Dispatchers.IO) {
        val dir = presetDir(preset).apply { mkdirs() }
        downloadAll(
            listOfNotNull(
                preset.mmprojFile?.let { RemoteFile(preset.url(it), File(dir, it), preset.mmprojSize, preset.mmprojSha256) },
                RemoteFile(preset.url(preset.modelFile), File(dir, preset.modelFile), preset.modelSize, preset.modelSha256),
            ),
            onProgress,
        )
    }

    /** A file to download and exactly what it must be once complete. */
    private class RemoteFile(val url: String, val target: File, val size: Long, val sha256: String)

    private suspend fun downloadAll(files: List<RemoteFile>, onProgress: (Float, Boolean) -> Unit) {
        val total = files.sumOf { it.size }.coerceAtLeast(1)
        // say so now, not after gigabytes: what is still missing (finished and partial files count) plus some room
        val missing = files.sumOf { f ->
            when {
                f.target.length() == f.size -> 0L
                else -> f.size - File(f.target.path + ".part").let { if (it.exists()) it.length().coerceAtMost(f.size) else 0L }
            }
        }
        files.firstOrNull()?.target?.parentFile?.let { dir ->
            dir.mkdirs()
            val free = dir.usableSpace
            if (missing > 0 && free < missing + (200L shl 20)) {
                error("Not enough free space: this needs ${Formatter.formatShortFileSize(context, missing + (200L shl 20))}, " +
                    "the phone has ${Formatter.formatShortFileSize(context, free)} free.")
            }
        }
        var doneBefore = 0L
        for (f in files) {
            f.target.parentFile?.mkdirs()
            if (!isVerified(f.target, f.size, f.sha256) && f.target.length() == f.size) {
                // complete but never verified (older app version): check it instead of downloading again
                if (f.sha256.isEmpty() || sha256Of(f.target) { p -> onProgress(p, true) } == f.sha256) {
                    markerOf(f.target).writeText(f.sha256)
                } else {
                    f.target.delete()
                    markerOf(f.target).delete()
                }
            }
            if (!isVerified(f.target, f.size, f.sha256)) {
                f.target.delete()
                val base = doneBefore
                downloadFile(f.url, f.target, f.size, f.sha256,
                    onBytes = { bytes -> onProgress(((base + bytes).toFloat() / total).coerceIn(0f, 1f), false) },
                    onVerify = { p -> onProgress(p, true) })
            }
            doneBefore += f.size
        }
        onProgress(1f, false)
    }

    // ------------------------------------------------------------------ prompt helper model

    fun promptHelperFile() = File(modelsDir, "helper/" + PromptHelperModel.FILE)

    fun isPromptHelperDownloaded(): Boolean =
        isVerified(promptHelperFile(), PromptHelperModel.SIZE, PromptHelperModel.SHA256)

    /** Downloads the prompt helper model (resumable, verified). [onProgress]: 0..1, verifying. */
    suspend fun downloadPromptHelper(onProgress: (Float, Boolean) -> Unit) = withContext(Dispatchers.IO) {
        downloadAll(
            listOf(RemoteFile(PromptHelperModel.URL, promptHelperFile(), PromptHelperModel.SIZE, PromptHelperModel.SHA256)),
            onProgress,
        )
    }

    fun deletePromptHelper() {
        promptHelperFile().delete()
        markerOf(promptHelperFile()).delete()
    }

    // ------------------------------------------------------------------ image models

    fun imageDir(preset: ImageModelPreset) = File(modelsDir, "image/" + preset.id)

    fun imageFiles(preset: ImageModelPreset): Pair<File, File?> =
        File(imageDir(preset), preset.file) to preset.taesd?.let { File(taesdDir(), it.file) }

    /** The LLM text encoder file of a preset that uses one. */
    fun imageLlmFile(preset: ImageModelPreset): File? = preset.llm?.let { File(imageDir(preset), it.file) }

    /** A model file converted on the device: its marker names the verified source and the type. */
    private fun convertedMarker(sha256: String, type: Int) = "converted:$sha256:$type"
    private fun isConverted(file: File, sha256: String, type: Int): Boolean =
        file.length() > 0 && runCatching { markerOf(file).readText().trim() == convertedMarker(sha256, type) }.getOrDefault(false)

    /** One file of a preset: downloaded as-is, or downloaded as a source and converted. */
    private class ImagePart(val url: String, val target: File, val size: Long, val sha256: String, val convertType: Int, val source: File?)

    private fun imageParts(preset: ImageModelPreset): List<ImagePart> {
        val dir = imageDir(preset)
        val (model, taesd) = imageFiles(preset)
        return listOfNotNull(
            preset.taesd?.let { ImagePart(it.url, taesd!!, it.sizeBytes, it.sha256, -1, null) },
            preset.llm?.let {
                ImagePart(it.url, File(dir, it.file), it.sizeBytes, it.sha256, it.convertType,
                    if (it.convertType >= 0) File(dir, it.sourceFile) else null)
            },
            ImagePart(preset.url, model, preset.sizeBytes, preset.sha256, preset.convertType,
                if (preset.convertType >= 0) File(dir, preset.sourceFile) else null),
        )
    }

    private fun isReady(p: ImagePart) =
        if (p.convertType >= 0) isConverted(p.target, p.sha256, p.convertType) else isVerified(p.target, p.size, p.sha256)

    fun isDownloaded(preset: ImageModelPreset): Boolean = imageParts(preset).all { isReady(it) }

    /**
     * Downloads an image model (and the decoder / text encoder it uses). Resumable, verified.
     * Files with a conversion are downloaded as the publisher's original, quantized with
     * [convert] (input, output, sd_type_t), and the original is deleted.
     * [onProgress]: 0..1, verifying; [onConverting] is called before each conversion.
     */
    suspend fun download(
        preset: ImageModelPreset,
        convert: suspend (File, File, Int) -> Unit = { _, _, _ -> error("conversion not available") },
        onConverting: () -> Unit = {},
        onProgress: (Float, Boolean) -> Unit,
    ) = withContext(Dispatchers.IO) {
        val todo = imageParts(preset).filter { !isReady(it) }
        downloadAll(todo.map { RemoteFile(it.url, it.source ?: it.target, it.size, it.sha256) }, onProgress)
        for (p in todo.filter { it.convertType >= 0 }) {
            onConverting()
            val part = File(p.target.path + ".part")
            part.delete()
            try {
                convert(p.source!!, part, p.convertType)
                check(part.length() > 0) { "Converting ${p.source.name} produced no output" }
                p.target.delete()
                check(part.renameTo(p.target)) { "Could not save ${p.target.name}" }
            } finally {
                part.delete()
            }
            markerOf(p.target).writeText(convertedMarker(p.sha256, p.convertType))
            p.source.delete() // the original isn't needed any more
            markerOf(p.source).delete()
        }
    }

    fun deleteImageModel(preset: ImageModelPreset) { imageDir(preset).deleteRecursively() }

    // ---------------------------------------------- sharing image models between the two apps
    // The standard and experimental builds are separate apps with separate private storage, and
    // Android doesn't let file managers into it. Export copies a downloaded preset's ready files
    // (already converted) plus a small manifest into a folder the user picks; Import in the other
    // app copies them back in. Nothing is trusted blindly: file names come from the preset, plain
    // downloads must match the preset's checksum, converted files must match the manifest's
    // checksum (computed by the exporting app) and be valid GGUF.

    private fun manifestName(preset: ImageModelPreset) = "${preset.id}.llamachat-image.json"

    /** Copies [preset]'s files into the folder [treeUri]. [onProgress]: 0..1 */
    suspend fun exportImageModel(preset: ImageModelPreset, treeUri: Uri, onProgress: (Float) -> Unit) = withContext(Dispatchers.IO) {
        check(isDownloaded(preset)) { "${preset.title} isn't downloaded" }
        val resolver = context.contentResolver
        val parent = DocumentsContract.buildDocumentUriUsingTree(treeUri, DocumentsContract.getTreeDocumentId(treeUri))
        val parts = imageParts(preset)
        val total = parts.sumOf { it.target.length() } * 2 // copy + checksum
        var done = 0L
        val entries = org.json.JSONArray()
        for (p in parts) {
            val doc = DocumentsContract.createDocument(resolver, parent, "application/octet-stream", p.target.name)
                ?: error("Could not create ${p.target.name} in that folder")
            val digest = java.security.MessageDigest.getInstance("SHA-256")
            resolver.openOutputStream(doc, "w")!!.use { out ->
                p.target.inputStream().use { input ->
                    val buf = ByteArray(1 shl 20)
                    while (true) {
                        currentCoroutineContext().ensureActive()
                        val n = input.read(buf)
                        if (n < 0) break
                        out.write(buf, 0, n)
                        digest.update(buf, 0, n)
                        done += 2L * n
                        onProgress(done.toFloat() / total)
                    }
                }
            }
            val sha = digest.digest().joinToString("") { "%02x".format(it) }
            entries.put(org.json.JSONObject().put("name", p.target.name).put("size", p.target.length()).put("sha256", sha))
        }
        val manifest = org.json.JSONObject().put("preset", preset.id).put("files", entries).toString(2)
        val doc = DocumentsContract.createDocument(resolver, parent, "application/json", manifestName(preset))
            ?: error("Could not create the manifest in that folder")
        resolver.openOutputStream(doc, "w")!!.use { it.write(manifest.toByteArray()) }
    }

    /**
     * Imports every preset exported into the folder [treeUri] (see [exportImageModel]) that isn't
     * downloaded here yet. @return the titles imported
     */
    suspend fun importImageModels(treeUri: Uri, onProgress: (Float) -> Unit): List<String> = withContext(Dispatchers.IO) {
        val resolver = context.contentResolver
        val children = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, DocumentsContract.getTreeDocumentId(treeUri))
        val docs = HashMap<String, Uri>() // display name -> document (first one wins)
        resolver.query(children, arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME), null, null, null)?.use { c ->
            while (c.moveToNext()) {
                val name = c.getString(1) ?: continue
                docs.putIfAbsent(name, DocumentsContract.buildDocumentUriUsingTree(treeUri, c.getString(0)))
            }
        }
        val presets = IMAGE_PRESETS.filter { docs.containsKey(manifestName(it)) }
        if (presets.isEmpty()) error("No exported image models in that folder (look for files ending in .llamachat-image.json)")
        val imported = ArrayList<String>()
        for (preset in presets) {
            if (isDownloaded(preset)) continue
            val manifest = resolver.openInputStream(docs.getValue(manifestName(preset)))!!.use {
                org.json.JSONObject(it.readBytes().decodeToString())
            }
            val listed = HashMap<String, org.json.JSONObject>()
            val arr = manifest.getJSONArray("files")
            for (i in 0 until arr.length()) arr.getJSONObject(i).let { listed[it.getString("name")] = it }
            val parts = imageParts(preset).filter { !isReady(it) }
            val total = parts.sumOf { listed[it.target.name]?.optLong("size") ?: 0L }.coerceAtLeast(1)
            var done = 0L
            for (p in parts) {
                val entry = listed[p.target.name] ?: error("${preset.title}: ${p.target.name} is missing from the export")
                val src = docs[p.target.name] ?: error("${preset.title}: ${p.target.name} is missing from the folder")
                val size = entry.getLong("size")
                p.target.parentFile?.mkdirs()
                val part = File(p.target.path + ".part")
                val digest = java.security.MessageDigest.getInstance("SHA-256")
                try {
                    resolver.openInputStream(src)!!.use { input ->
                        java.io.FileOutputStream(part).use { out ->
                            val buf = ByteArray(1 shl 20)
                            while (true) {
                                currentCoroutineContext().ensureActive()
                                val n = input.read(buf)
                                if (n < 0) break
                                out.write(buf, 0, n)
                                digest.update(buf, 0, n)
                                done += n
                                onProgress((done.toFloat() / total).coerceAtMost(1f))
                            }
                            out.flush()
                            out.fd.sync()
                        }
                    }
                    val sha = digest.digest().joinToString("") { "%02x".format(it) }
                    check(part.length() == size) { "${p.target.name}: incomplete copy" }
                    val marker = if (p.convertType >= 0) {
                        // converted by the other app: check it's the file it exported, and valid GGUF
                        check(sha == entry.getString("sha256")) { "${p.target.name} doesn't match the export (corrupted copy)" }
                        check(part.inputStream().use { val b = ByteArray(4); it.read(b) == 4 && String(b, Charsets.US_ASCII) == "GGUF" }) {
                            "${p.target.name} isn't a GGUF file"
                        }
                        convertedMarker(p.sha256, p.convertType)
                    } else {
                        check(sha == p.sha256) { "${p.target.name} doesn't match the official file (checksum mismatch)" }
                        p.sha256
                    }
                    p.target.delete()
                    check(part.renameTo(p.target)) { "Could not save ${p.target.name}" }
                    markerOf(p.target).writeText(marker)
                } finally {
                    part.delete()
                }
            }
            imported += preset.title
        }
        imported
    }


    /** Image models the user imported themselves (any stable-diffusion.cpp-supported file). */
    val customImageDir: File get() = File(modelsDir, "image/custom").apply { mkdirs() }

    fun customImageModels(): List<CustomImageModel> =
        customImageDir.listFiles().orEmpty()
            .filter { it.isFile && it.extension.lowercase() in CUSTOM_IMAGE_EXTENSIONS }
            .sortedBy { it.name.lowercase() }
            .map { CustomImageModel(it) }

    fun taesdDir() = File(modelsDir, "image/taesd")

    /** Fast decoder for SD 1.x/2.x ([xl] false) or SDXL ([xl] true) models, if present (downloaded with a preset or imported). */
    fun taesdFile(xl: Boolean): File? =
        File(taesdDir(), (if (xl) TAESDXL else TAESD).file).takeIf { isVerified(it, TAESD.sizeBytes, (if (xl) TAESDXL else TAESD).sha256) }

    /**
     * Copies an image-model file the user downloaded themselves into place. It must be one of the
     * presets' files (same file name), a TAESD / TAESDXL decoder, or the user's own model. @return what was imported
     */
    suspend fun importImageFile(uri: Uri, onProgress: (Float) -> Unit): String = withContext(Dispatchers.IO) {
        var name = ""
        var size = -1L
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { c ->
            if (c.moveToFirst()) { name = c.getString(0) ?: ""; size = c.getLong(1) }
        }
        val preset = IMAGE_PRESETS.firstOrNull { it.file.equals(name, ignoreCase = true) }
        // taesd.safetensors / taesdxl.safetensors, or the upstream name (which one is decided by checksum)
        val isTaesd = TAESD_FILES.any { it.file.equals(name, true) } || name.equals("diffusion_pytorch_model.safetensors", true)
        val ext = name.substringAfterLast('.', "").lowercase()
        var target = when {
            preset != null -> imageFiles(preset).first
            isTaesd -> File(taesdDir(), TAESD_FILES.firstOrNull { it.file.equals(name, true) }?.file ?: name)
            ext in CUSTOM_IMAGE_EXTENSIONS -> File(customImageDir, name) // your own model (e.g. a fine-tune)
            else -> error("$name isn't an image model file (.gguf, .safetensors or .ckpt).")
        }
        target.parentFile?.mkdirs()
        val part = File(target.path + ".part")
        context.contentResolver.openInputStream(uri)!!.use { input ->
            java.io.FileOutputStream(part).use { out ->
                val buf = ByteArray(1 shl 16)
                var total = 0L
                var last = 0L
                while (true) {
                    currentCoroutineContext().ensureActive()
                    val n = input.read(buf)
                    if (n < 0) break
                    out.write(buf, 0, n)
                    total += n
                    if (size > 0 && total - last > (1 shl 20)) { onProgress(total.toFloat() / size); last = total }
                }
                out.flush()
                out.fd.sync()
            }
        }
        checkImportedCopy(part, size, name)
        if (preset == null && !isTaesd) {
            // own model: no known checksum; complete copy + header checked above
            target.delete()
            check(part.renameTo(target)) { "Could not save $name" }
            return@withContext name
        }
        val sha = sha256Of(part) { onProgress(it) }
        val taesdMatch = if (isTaesd) TAESD_FILES.firstOrNull { it.sha256 == sha } else null
        val expectedSha = preset?.sha256 ?: taesdMatch?.sha256
        if (expectedSha == null || sha != expectedSha) {
            part.delete()
            error("$name doesn't match the expected file (checksum mismatch): it's corrupted or a different version.")
        }
        if (taesdMatch != null) target = File(taesdDir(), taesdMatch.file)
        target.delete()
        check(part.renameTo(target)) { "Could not save $name" }
        markerOf(target).writeText(expectedSha)
        preset?.title ?: if (taesdMatch == TAESDXL) "TAESDXL decoder" else "TAESD decoder"
    }

    /** Copies a user-picked GGUF into app storage (llama.cpp needs a real file path to mmap). */
    suspend fun import(uri: Uri, onProgress: (Float) -> Unit): File = withContext(Dispatchers.IO) {
        val resolver = context.contentResolver
        var name = "model.gguf"
        var size = -1L
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                c.getString(0)?.let { name = it }
                size = c.getLong(1)
            }
        }
        require(name.endsWith(".gguf", ignoreCase = true)) { "Please pick a .gguf file" }
        val dir = File(modelsDir, "imported").apply { mkdirs() }
        val target = File(dir, name)
        val part = File(dir, "$name.part")
        resolver.openInputStream(uri)!!.use { input ->
            java.io.FileOutputStream(part).use { out ->
                val buf = ByteArray(1 shl 16)
                var total = 0L
                var lastReport = 0L
                while (true) {
                    currentCoroutineContext().ensureActive()
                    val n = input.read(buf)
                    if (n < 0) break
                    out.write(buf, 0, n)
                    total += n
                    // throttled like downloads: a UI state write per 64 KB chunk is wasted work
                    if (size > 0 && total - lastReport > (1 shl 20)) {
                        onProgress(total.toFloat() / size); lastReport = total
                    }
                }
                out.flush()
                out.fd.sync()
            }
        }
        checkImportedCopy(part, size, name)
        target.delete()
        check(part.renameTo(target)) { "Could not save $name" }
        target
    }

    /** An imported copy must be complete and, for GGUF, start with the GGUF magic. */
    private fun checkImportedCopy(part: File, expectedSize: Long, name: String) {
        if (expectedSize > 0 && part.length() != expectedSize) {
            part.delete()
            error("Copying $name stopped early (${part.length()} of $expectedSize bytes). Try again.")
        }
        if (name.endsWith(".gguf", ignoreCase = true)) {
            val magic = ByteArray(4)
            val n = part.inputStream().use { it.read(magic) }
            if (n != 4 || String(magic, Charsets.US_ASCII) != "GGUF") {
                part.delete()
                error("$name isn't a valid GGUF file (it may be incomplete or corrupted).")
            }
        }
    }

    fun delete(file: File) {
        file.delete()
        markerOf(file).delete()
        file.parentFile?.takeIf { it != modelsDir && it.list().isNullOrEmpty() }?.delete()
    }
}
