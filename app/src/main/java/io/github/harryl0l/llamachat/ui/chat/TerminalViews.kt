package io.github.harryl0l.llamachat.ui.chat

import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material3.AssistChip
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExperimentalMaterial3ExpressiveApi
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LoadingIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.harryl0l.llamachat.ChatMessage
import io.github.harryl0l.llamachat.ChatViewModel

private val Mono = FontFamily.Monospace

/** A command the model asked to run: shown with Run / Skip, runs only after the user's OK. */
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
private fun CommandCard(msg: ChatMessage, vm: ChatViewModel) {
    val web = io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(msg.text)
    val outside = !web && io.github.harryl0l.llamachat.engine.CodeTools.touchesOutside(msg.text)
    Surface(
        color = MaterialTheme.colorScheme.inverseSurface,
        contentColor = MaterialTheme.colorScheme.inverseOnSurface,
        shape = RoundedCornerShape(16.dp),
        modifier = Modifier.widthIn(max = 380.dp).fillMaxWidth(),
    ) {
        Column(Modifier.padding(horizontal = 14.dp, vertical = 10.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(if (web) Icons.Rounded.Public else Icons.Rounded.Terminal, null, Modifier.size(16.dp))
                Spacer(Modifier.size(6.dp))
                Text(
                    when (msg.cmdState) {
                        0 -> if (web) "The model wants to look this up online:" else "The model wants to run this in the workspace:"
                        1 -> if (web) "Looked up online" else "Ran in the workspace"
                        else -> "Not run"
                    },
                    style = MaterialTheme.typography.labelMedium,
                )
            }
            Spacer(Modifier.size(6.dp))
            SelectionContainer {
                Text((if (web) "" else "$ ") + msg.text, fontFamily = Mono, fontSize = 12.sp, lineHeight = 16.sp,
                    modifier = Modifier.horizontalScroll(rememberScrollState()))
            }
            if (web && msg.cmdState == 0) {
                Text(
                    "This text is sent to the internet. Check it holds nothing private.",
                    style = MaterialTheme.typography.labelSmall,
                    modifier = Modifier.padding(top = 6.dp),
                )
            }
            if (outside && msg.cmdState == 0) {
                Text(
                    "⚠ This reaches outside the workspace folder (absolute path or ..). It could read or change the " +
                        "app's other files. Only run it if you understand it.",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.errorContainer,
                    modifier = Modifier.padding(top = 6.dp),
                )
            }
            if (msg.cmdState == 0) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 8.dp)) {
                    androidx.compose.material3.Button(onClick = { vm.approveCommand(msg) }, enabled = !vm.generating) {
                        Icon(Icons.Rounded.PlayArrow, null, Modifier.size(18.dp))
                        Spacer(Modifier.size(4.dp))
                        Text(if (web) "Allow" else "Run")
                    }
                    androidx.compose.material3.OutlinedButton(onClick = { vm.skipCommand(msg) }) { Text("Skip") }
                }
            }
        }
    }
}

/** What a lookup did, in words: (while running, when done). */
private fun lookupLabel(command: String): Pair<String, String> {
    val c = command.trim()
    val arg = c.substringAfter(' ', "").trim()
    return when (c.substringBefore(' ')) {
        "termux_pkg" -> "Checking Termux packages for $arg" to "Checked Termux packages · $arg"
        "web_search" -> "Searching for $arg" to "Searched · $arg"
        else -> {
            val u = arg.substringBefore(' ').removePrefix("https://").removePrefix("http://").removePrefix("www.").trimEnd('/')
            val short = if (u.length > 48) u.take(47) + "…" else u
            "Reading $short" to "Read · $short"
        }
    }
}

/**
 * A web lookup, like Claude's tool steps: one quiet line ("Checked Termux packages · htop") that opens to
 * show what came back. With "Ask before each lookup" on, it waits for Allow first.
 */
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
private fun LookupLine(msg: ChatMessage, vm: ChatViewModel) {
    val (running, done) = lookupLabel(msg.text)
    val output = vm.messages.firstOrNull { it.id > msg.id && it.tool == 1 && it.text.startsWith("$ " + msg.text.trim()) }?.text
    val failed = output != null && Regex("""\n\((exit code [1-9]\d*|stopped after the time limit)\)$""").containsMatchIn(output)
    var open by remember(msg.id) { mutableStateOf(false) }
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    Column(Modifier.fillMaxWidth().animateContentSize().padding(horizontal = 4.dp)) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .then(if (output != null) Modifier.clickable { open = !open } else Modifier)
                .padding(horizontal = 8.dp, vertical = 6.dp),
        ) {
            if (msg.cmdState == 1 && output == null) {
                androidx.compose.material3.CircularProgressIndicator(Modifier.size(14.dp), strokeWidth = 2.dp, color = muted)
            } else {
                Icon(Icons.Rounded.Public, null, Modifier.size(16.dp), tint = muted)
            }
            Spacer(Modifier.size(8.dp))
            Text(
                when {
                    msg.cmdState == 0 -> "Look up online? $running"
                    msg.cmdState == 2 -> "Not looked up · ${done.substringAfter(" · ")}"
                    output == null -> "$running…"
                    failed -> "Couldn't look it up · ${done.substringAfter(" · ")}"
                    else -> done
                },
                style = MaterialTheme.typography.labelLarge,
                color = muted,
                maxLines = if (open) 3 else 1,
                overflow = androidx.compose.ui.text.style.TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f, fill = false),
            )
            if (output != null) {
                Icon(
                    if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, if (open) "Hide" else "Show",
                    Modifier.size(18.dp), tint = muted,
                )
            }
        }
        if (msg.cmdState == 0) {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp), modifier = Modifier.padding(start = 4.dp)) {
                androidx.compose.material3.TextButton(onClick = { vm.approveCommand(msg) }, enabled = !vm.generating) { Text("Allow") }
                androidx.compose.material3.TextButton(onClick = { vm.skipCommand(msg) }) { Text("Skip") }
            }
        }
        if (open && output != null) {
            // what came back, without the command line and the "from the web" marker the model gets
            val shown = output.lines().drop(1).filterNot { it == io.github.harryl0l.llamachat.engine.WebTools.UNTRUSTED }
                .joinToString("\n").trim()
            Surface(
                color = MaterialTheme.colorScheme.surfaceContainerHigh,
                shape = RoundedCornerShape(16.dp),
                modifier = Modifier.padding(start = 8.dp, end = 8.dp, bottom = 4.dp).widthIn(max = 380.dp),
            ) {
                SelectionContainer {
                    Text(shown, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(12.dp))
                }
            }
        }
    }
}

/** A tool run in the chat (e.g. ShellCheck on the model's script), drawn like a terminal. Long output folds. */
@Composable
fun ToolCard(msg: ChatMessage, vm: ChatViewModel) {
    if (msg.tool == 3 && io.github.harryl0l.llamachat.engine.WebTools.isWebCommand(msg.text)) { LookupLine(msg, vm); return }
    if (msg.tool == 3) { CommandCard(msg, vm); return }
    var open by remember(msg.id) { mutableStateOf(false) }
    val lines = msg.text.lines()
    val long = lines.size > 8
    val shown = if (long && !open) lines.take(8).joinToString("\n") + "\n…" else msg.text
    Surface(
        color = MaterialTheme.colorScheme.inverseSurface,
        contentColor = MaterialTheme.colorScheme.inverseOnSurface,
        shape = RoundedCornerShape(16.dp),
        modifier = Modifier.widthIn(max = 380.dp).fillMaxWidth().animateContentSize()
            .then(if (long) Modifier.clickable { open = !open } else Modifier),
    ) {
        Column(Modifier.padding(horizontal = 14.dp, vertical = 10.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Rounded.Terminal, null, Modifier.size(16.dp))
                Spacer(Modifier.size(6.dp))
                Text(
                    if (msg.tool == 1) "Tool output: sent to the model" else "Tools",
                    style = MaterialTheme.typography.labelMedium,
                )
            }
            Spacer(Modifier.size(6.dp))
            SelectionContainer {
                Text(shown, fontFamily = Mono, fontSize = 12.sp, lineHeight = 16.sp,
                    modifier = Modifier.horizontalScroll(rememberScrollState()))
            }
            if (long) {
                Text(if (open) "Tap to fold" else "Tap to show all ${lines.size} lines",
                    style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
            }
        }
    }
}

/**
 * The terminal: commands run with Android's shell in the app's workspace folder, where checked
 * scripts are saved (build.sh, script.sh). `shellcheck` is available as a command. Not interactive:
 * each command runs to completion (60 s at most) and its output is shown.
 */
@OptIn(ExperimentalMaterial3Api::class, ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun TerminalScreen(vm: ChatViewModel, onBack: () -> Unit) {
    var command by rememberSaveable { mutableStateOf("") }
    val listState = rememberLazyListState()
    LaunchedEffect(vm.terminal.size) { if (vm.terminal.isNotEmpty()) listState.animateScrollToItem(vm.terminal.size - 1) }
    fun submit() {
        vm.runTerminal(command)
        command = ""
    }
    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("Terminal") },
                navigationIcon = {
                    IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Back") }
                },
            )
        },
    ) { padding ->
        Column(Modifier.fillMaxSize().padding(padding).imePadding()) {
            Surface(
                color = MaterialTheme.colorScheme.inverseSurface,
                contentColor = MaterialTheme.colorScheme.inverseOnSurface,
                shape = RoundedCornerShape(20.dp),
                modifier = Modifier.weight(1f).fillMaxWidth().padding(horizontal = 12.dp),
            ) {
                LazyColumn(
                    state = listState,
                    contentPadding = PaddingValues(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    if (vm.terminal.isEmpty()) {
                        item {
                            Text(
                                "Workspace: ${vm.codeTools.workspace.absolutePath}\n" +
                                    "Scripts from the chat are saved here (build.sh, script.sh).\n" +
                                    (if (vm.codeTools.available) "shellcheck is available.\n" else "shellcheck isn't in this build.\n") +
                                    "Commands run to completion (no interactive programs); 'clear' clears.",
                                fontFamily = Mono, fontSize = 12.sp, lineHeight = 16.sp,
                            )
                        }
                    }
                    items(vm.terminal) { r ->
                        SelectionContainer {
                            Column {
                                Text("$ ${r.command}", fontFamily = Mono, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                                if (r.output.isNotEmpty()) {
                                    Text(r.output, fontFamily = Mono, fontSize = 12.sp, lineHeight = 16.sp,
                                        modifier = Modifier.horizontalScroll(rememberScrollState()))
                                }
                                if (r.timedOut) Text("(stopped after the time limit)", fontFamily = Mono, fontSize = 11.sp)
                                else if (r.exitCode != 0) Text("(exit code ${r.exitCode})", fontFamily = Mono, fontSize = 11.sp)
                            }
                        }
                    }
                    if (vm.terminalBusy) item { LoadingIndicator(Modifier.size(28.dp)) }
                }
            }
            LazyRow(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
            ) {
                items(listOf("ls -l", "cat build.sh", "shellcheck build.sh", "termux_lint build.sh", "cat script.sh", "shellcheck script.sh", "termux_docs")) { c ->
                    AssistChip(onClick = { vm.runTerminal(c) }, label = { Text(c, fontFamily = Mono, fontSize = 12.sp) })
                }
            }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.fillMaxWidth().navigationBarsPadding().padding(start = 12.dp, end = 12.dp, bottom = 10.dp),
            ) {
                OutlinedTextField(
                    value = command,
                    onValueChange = { command = it },
                    placeholder = { Text("command", fontFamily = Mono) },
                    textStyle = MaterialTheme.typography.bodyMedium.copy(fontFamily = Mono),
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go, autoCorrectEnabled = false),
                    keyboardActions = KeyboardActions(onGo = { submit() }),
                    shape = RoundedCornerShape(24.dp),
                    modifier = Modifier.weight(1f),
                )
                Spacer(Modifier.size(8.dp))
                FilledIconButton(onClick = { submit() }, enabled = command.isNotBlank() && !vm.terminalBusy) {
                    Icon(Icons.Rounded.PlayArrow, "Run")
                }
            }
        }
    }
}
