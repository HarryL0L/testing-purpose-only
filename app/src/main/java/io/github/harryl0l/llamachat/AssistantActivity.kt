package io.github.harryl0l.llamachat

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import android.speech.RecognitionListener
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.harryl0l.llamachat.engine.EngineState
import io.github.harryl0l.llamachat.ui.assistant.AssistantOverlay
import io.github.harryl0l.llamachat.ui.chat.MessageBubble
import io.github.harryl0l.llamachat.ui.theme.LlamaChatTheme
import kotlinx.coroutines.delay

/**
 * The assistant bar: opens over whatever is on screen when LlamaChat is the phone's digital
 * assistant (or from "Try it" in the settings). See-through; a tap outside closes it.
 */
class AssistantActivity : ComponentActivity() {
    private val vm by lazy { LlamaApp.chat(this) }

    // the bar keeps its own text, so a draft in the app is left alone
    private var text by mutableStateOf("")
    /** the first message from the bar starts a new chat; the ones after it continue that chat */
    private var asked by mutableStateOf(false)
    private var listening by mutableStateOf(false)
    private var note by mutableStateOf<String?>(null)
    private var recognizer: SpeechRecognizer? = null

    private val micPermission = registerForActivityResult(ActivityResultContracts.RequestPermission()) { ok ->
        if (ok) listen() else note = "Allow the microphone to speak your question"
    }
    private val filePicker = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) vm.attachFile(uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        savedInstanceState?.let { text = it.getString("text", ""); asked = it.getBoolean("asked") }
        // speech is turned into text on the phone or not at all: no mic button without that
        val micAvailable = SpeechRecognizer.isOnDeviceRecognitionAvailable(this)
        setContent {
            LlamaChatTheme {
                val state by vm.engineState.collectAsStateWithLifecycle()
                LaunchedEffect(vm.snackbar) { vm.snackbar?.let { note = it; vm.snackbar = null } }
                LaunchedEffect(note) { if (note != null) { delay(5000); note = null } }
                AssistantOverlay(
                    text = text,
                    onText = { text = it },
                    status = note ?: when {
                        listening -> "Listening…"
                        vm.assistantWaiting || state is EngineState.Loading -> "Loading the model…"
                        else -> vm.importingFile?.let { "Reading $it…" }
                    },
                    files = vm.pendingFiles.map { it.name },
                    onRemoveFile = { i -> vm.pendingFiles.getOrNull(i)?.let(vm::removeFile) },
                    messages = if (asked) vm.messages.asReversed() else emptyList(),
                    messageKey = { it.id },
                    message = { MessageBubble(it, vm) { openApp() } },
                    busy = vm.generating || vm.assistantWaiting,
                    listening = listening,
                    onMic = if (micAvailable) ::toggleMic else null,
                    onAdd = { filePicker.launch(arrayOf("*/*")) },
                    onSend = ::send,
                    onStop = vm::stopAssistant,
                    onOpenApp = ::openApp,
                    onDismiss = ::finish,
                )
            }
        }
    }

    private fun send() {
        val q = text.trim()
        if ((q.isEmpty() && vm.pendingFiles.isEmpty()) || vm.importingFile != null) return
        recognizer?.cancel(); listening = false
        if (vm.askFromAssistant(q, newChat = !asked, onNotSent = { if (text.isEmpty()) text = q })) { text = ""; asked = true }
    }

    private fun openApp() {
        startActivity(Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        finish()
    }

    private fun toggleMic() {
        if (listening) { recognizer?.stopListening(); listening = false; return }
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) listen()
        else micPermission.launch(Manifest.permission.RECORD_AUDIO)
    }

    private fun listen() {
        val r = recognizer ?: SpeechRecognizer.createOnDeviceSpeechRecognizer(this).also { recognizer = it }
        val before = text.trim().let { if (it.isEmpty()) "" else "$it " }
        fun heard(b: Bundle?) = b?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)?.firstOrNull()?.takeIf { it.isNotBlank() }
        r.setRecognitionListener(object : RecognitionListener {
            override fun onPartialResults(b: Bundle?) { if (listening) heard(b)?.let { text = before + it } }
            override fun onResults(b: Bundle?) { if (listening) heard(b)?.let { text = before + it }; listening = false }
            override fun onError(error: Int) {
                listening = false
                note = when (error) {
                    SpeechRecognizer.ERROR_NO_MATCH, SpeechRecognizer.ERROR_SPEECH_TIMEOUT -> "Didn't catch that"
                    SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED, SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE ->
                        "This phone has no offline speech pack for your language"
                    else -> "Speech input failed (error $error)"
                }
            }
            override fun onReadyForSpeech(p: Bundle?) {}
            override fun onBeginningOfSpeech() {}
            override fun onRmsChanged(v: Float) {}
            override fun onBufferReceived(b: ByteArray?) {}
            override fun onEndOfSpeech() {}
            override fun onEvent(t: Int, p: Bundle?) {}
        })
        listening = true
        r.startListening(
            Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                .putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true)
        )
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString("text", text)
        outState.putBoolean("asked", asked)
    }

    override fun onStop() {
        super.onStop()
        recognizer?.cancel() // never listens while the bar isn't visible
        listening = false
    }

    override fun onDestroy() {
        recognizer?.destroy()
        super.onDestroy()
    }
}
