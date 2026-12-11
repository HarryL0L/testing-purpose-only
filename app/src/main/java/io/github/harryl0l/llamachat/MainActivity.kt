package io.github.harryl0l.llamachat

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import io.github.harryl0l.llamachat.ui.chat.ChatScreen
import io.github.harryl0l.llamachat.ui.models.ModelsScreen
import io.github.harryl0l.llamachat.ui.theme.LlamaChatTheme

class MainActivity : ComponentActivity() {
    private val vm: ChatViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        setContent {
            LlamaChatTheme {
                // 0 = chat, 1 = models & settings, 2 = terminal
                var screen by rememberSaveable { mutableStateOf(0) }
                androidx.activity.compose.BackHandler(enabled = screen != 0) { screen = 0 }
                val spec = MaterialTheme.motionScheme.defaultSpatialSpec<androidx.compose.ui.unit.IntOffset>()
                AnimatedContent(
                    targetState = screen,
                    transitionSpec = {
                        if (targetState != 0) slideInHorizontally(spec) { it } togetherWith slideOutHorizontally(spec) { -it / 3 }
                        else slideInHorizontally(spec) { -it / 3 } togetherWith slideOutHorizontally(spec) { it }
                    },
                    label = "screens",
                ) { s ->
                    when (s) {
                        1 -> ModelsScreen(vm, onBack = { screen = 0 })
                        2 -> io.github.harryl0l.llamachat.ui.chat.TerminalScreen(vm, onBack = { screen = 0 })
                        else -> ChatScreen(vm, onOpenModels = { screen = 1 }, onOpenTerminal = { screen = 2 })
                    }
                }
            }
        }
    }
}
