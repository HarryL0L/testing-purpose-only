package io.github.harryl0l.llamachat.ui.assistant

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.OpenInFull
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

// near-black glass in both light and dark mode: it sits on top of other apps
private val Glass = Color(0xF20B0F14)
private val GlassEdge = Brush.verticalGradient(listOf(Color(0x1FFFFFFF), Color(0x4D8FB4D9)))
private val OnGlass = Color(0xFFE8EAED)
private val OnGlassDim = Color(0xFFB4B9C0)

/** The floating bar, with the conversation (once there is one) in a card above it. */
@Composable
fun <T> AssistantOverlay(
    text: String,
    onText: (String) -> Unit,
    status: String?,
    files: List<String>,
    onRemoveFile: (Int) -> Unit,
    messages: List<T>, // newest first
    messageKey: (T) -> Any,
    message: @Composable (T) -> Unit,
    busy: Boolean,
    listening: Boolean,
    onMic: (() -> Unit)?,
    onAdd: () -> Unit,
    onSend: () -> Unit,
    onStop: () -> Unit,
    onOpenApp: () -> Unit,
    onDismiss: () -> Unit,
) {
    BoxWithConstraints(
        Modifier.fillMaxSize()
            .clickable(rememberTaps(), indication = null, onClickLabel = "Close", onClick = onDismiss)
            .statusBarsPadding().navigationBarsPadding().imePadding()
            .padding(horizontal = 20.dp, vertical = 12.dp),
        contentAlignment = Alignment.BottomCenter,
    ) {
        val cardMax = (maxHeight - 150.dp).coerceIn(0.dp, 520.dp)
        Column(Modifier.widthIn(max = 560.dp).fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            if (messages.isNotEmpty()) {
                Surface(
                    color = MaterialTheme.colorScheme.surface,
                    shape = RoundedCornerShape(32.dp),
                    modifier = Modifier.fillMaxWidth().heightIn(max = cardMax).animateContentSize()
                        .clickable(rememberTaps(), indication = null) {}, // a tap on the card doesn't close
                ) {
                    val list = rememberLazyListState()
                    LaunchedEffect(messages.size) { list.animateScrollToItem(0) }
                    LazyColumn(
                        state = list,
                        reverseLayout = true,
                        contentPadding = PaddingValues(14.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp, Alignment.Bottom),
                    ) { items(messages, key = messageKey) { message(it) } }
                }
            }
            AnimatedVisibility(status != null) { Pill(status.orEmpty()) }
            files.forEachIndexed { i, name -> Pill(name, Icons.Rounded.Close, "Remove") { onRemoveFile(i) } }
            if (messages.isNotEmpty() && status == null) Pill("Continue in LlamaChat", Icons.Rounded.OpenInFull, null, onOpenApp)

            Column(
                Modifier.fillMaxWidth().clip(RoundedCornerShape(40.dp)).background(Glass)
                    .border(1.dp, GlassEdge, RoundedCornerShape(40.dp))
                    .clickable(rememberTaps(), indication = null) {}
                    .pointerInput(Unit) {
                        var pulled = 0f
                        detectVerticalDragGestures(
                            onDragStart = { pulled = 0f },
                            onDragEnd = { if (pulled > 60.dp.toPx()) onDismiss() },
                        ) { _, dy -> pulled += dy }
                    }
                    .padding(start = 14.dp, end = 14.dp, top = 6.dp, bottom = 12.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Box(Modifier.size(30.dp, 3.dp).background(Color(0x66FFFFFF), CircleShape))
                Row(Modifier.fillMaxWidth().padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    BarButton(Icons.Rounded.Add, "Add a file", enabled = !busy, onClick = onAdd)
                    BasicTextField(
                        value = text,
                        onValueChange = onText,
                        textStyle = MaterialTheme.typography.titleLarge.copy(color = OnGlass),
                        cursorBrush = SolidColor(OnGlass),
                        maxLines = 5,
                        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                        keyboardActions = KeyboardActions(onSend = { if (!busy) onSend() }),
                        modifier = Modifier.weight(1f).padding(horizontal = 6.dp, vertical = 10.dp),
                        decorationBox = { field ->
                            if (text.isEmpty()) {
                                Text("Ask LlamaChat", color = OnGlass, style = MaterialTheme.typography.titleLarge,
                                    maxLines = 1, overflow = TextOverflow.Ellipsis)
                            }
                            field()
                        },
                    )
                    if (onMic != null && !busy && (text.isBlank() || listening)) BarButton(Icons.Rounded.Mic, if (listening) "Stop listening" else "Speak", filled = listening, onClick = onMic)
                    if (busy) BarButton(Icons.Rounded.Stop, "Stop", filled = true, onClick = onStop)
                    else if (text.isNotBlank() || files.isNotEmpty() || onMic == null)
                        BarButton(Icons.Rounded.ArrowUpward, "Send", filled = text.isNotBlank() || files.isNotEmpty(), onClick = onSend)
                }
            }
        }
    }
}

@Composable
private fun rememberTaps() = androidx.compose.runtime.remember { MutableInteractionSource() }

@Composable
private fun BarButton(icon: ImageVector, label: String, enabled: Boolean = true, filled: Boolean = false, onClick: () -> Unit) {
    IconButton(
        onClick = onClick,
        enabled = enabled,
        colors = IconButtonDefaults.iconButtonColors(
            containerColor = if (filled) OnGlass else Color.Transparent,
            contentColor = if (filled) Color(0xFF0B0F14) else OnGlass,
            disabledContentColor = OnGlassDim.copy(alpha = 0.4f),
        ),
        modifier = Modifier.size(48.dp),
    ) { Icon(icon, label, Modifier.size(28.dp)) }
}

@Composable
private fun Pill(text: String, icon: ImageVector? = null, iconLabel: String? = null, onClick: (() -> Unit)? = null) {
    Row(
        Modifier.clip(CircleShape).background(Glass).border(1.dp, GlassEdge, CircleShape)
            .clickable(enabled = onClick != null) { onClick?.invoke() }
            .padding(horizontal = 18.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        if (icon != null) Icon(icon, iconLabel, Modifier.size(18.dp), tint = OnGlass)
        Text(text, color = OnGlass, style = MaterialTheme.typography.bodyLarge, maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}
