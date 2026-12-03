package io.github.harryl0l.llamachat.ui.chat

import android.content.Intent
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import androidx.compose.foundation.Image
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.BrokenImage
import androidx.compose.material.icons.rounded.Download
import androidx.compose.material.icons.rounded.OpenInBrowser
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3ExpressiveApi
import androidx.compose.material3.Icon
import androidx.compose.material3.LoadingIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.harryl0l.llamachat.ChatMessage
import io.github.harryl0l.llamachat.ChatViewModel
import io.github.harryl0l.llamachat.data.WebImage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File

/** Decodes [file] scaled down to about [maxPx] on its long side (thumbnails stay small in memory). */
private fun decodeScaled(file: File, maxPx: Int): Bitmap? {
    val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    BitmapFactory.decodeFile(file.path, bounds)
    if (bounds.outWidth <= 0) return null
    var sample = 1
    while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= maxPx) sample *= 2
    return BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply { inSampleSize = sample })
}

/** null while loading; Result.failure if it couldn't be loaded */
@Composable
private fun rememberWebBitmap(vm: ChatViewModel, img: WebImage, thumb: Boolean, maxPx: Int): Result<Bitmap>? {
    val state by produceState<Result<Bitmap>?>(null, img, thumb) {
        value = runCatching {
            val f = vm.webImageFile(img, thumb)
            withContext(Dispatchers.IO) { decodeScaled(f, maxPx) } ?: error("not an image")
        }
    }
    return state
}

/** Image search results in the chat: a small grid of thumbnails; tapping one opens it full screen. */
@Composable
fun WebImageResults(msg: ChatMessage, vm: ChatViewModel, onOpen: (WebImage) -> Unit) {
    Column(Modifier.fillMaxWidth().padding(start = 4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        if (msg.streaming) {
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp)) {
                LoadingIndicator(Modifier.size(32.dp))
                Spacer(Modifier.size(8.dp))
                Text(msg.status ?: "Searching…", style = MaterialTheme.typography.bodyMedium)
            }
            return@Column
        }
        if (msg.text.isNotEmpty()) {
            Text(
                msg.text,
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 8.dp),
            )
        }
        // rows of 3 small squares (a lazy grid can't sit inside the chat's lazy list)
        msg.webImages.chunked(3).forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                row.forEach { img -> WebThumb(vm, img) { onOpen(img) } }
            }
        }
    }
}

@Composable
private fun WebThumb(vm: ChatViewModel, img: WebImage, onClick: () -> Unit) {
    val bmp = rememberWebBitmap(vm, img, thumb = true, maxPx = 320)
    Surface(
        color = MaterialTheme.colorScheme.surfaceContainerHigh,
        shape = RoundedCornerShape(16.dp),
        modifier = Modifier.size(104.dp).clip(RoundedCornerShape(16.dp)).clickable(onClick = onClick),
    ) {
        Box(contentAlignment = Alignment.Center) {
            val b = bmp?.getOrNull()
            when {
                b != null -> Image(b.asImageBitmap(), img.title, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                bmp == null -> LoadingIndicator(Modifier.size(28.dp))
                else -> Icon(Icons.Rounded.BrokenImage, "Couldn't load", tint = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
    }
}

/** Full-screen view of a search result: the large image, where it's from, Save and Open page. */
@Composable
fun WebImageViewer(img: WebImage, vm: ChatViewModel, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val bmp = rememberWebBitmap(vm, img, thumb = false, maxPx = 2048)
    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Surface(color = MaterialTheme.colorScheme.surface, modifier = Modifier.fillMaxSize()) {
            Column(
                Modifier.fillMaxSize().padding(16.dp),
                verticalArrangement = Arrangement.Center,
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                val b = bmp?.getOrNull()
                when {
                    b != null -> Image(
                        b.asImageBitmap(), img.title,
                        modifier = Modifier.fillMaxWidth().weight(1f, fill = false).clip(RoundedCornerShape(24.dp)),
                        contentScale = ContentScale.Fit,
                    )
                    bmp == null -> LoadingIndicator()
                    else -> Text("Couldn't load this image", color = MaterialTheme.colorScheme.error)
                }
                Spacer(Modifier.size(12.dp))
                Text(img.title, style = MaterialTheme.typography.titleSmall, maxLines = 2, overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.widthIn(max = 480.dp))
                val credit = listOf(img.credit, img.license, img.source).filter { it.isNotBlank() }.joinToString(" · ")
                if (credit.isNotEmpty()) {
                    Text(credit, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 2, overflow = TextOverflow.Ellipsis, modifier = Modifier.widthIn(max = 480.dp))
                }
                Spacer(Modifier.size(12.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = onDismiss, shapes = ButtonDefaults.shapes()) { Text("Close") }
                    if (img.page.isNotBlank()) {
                        OutlinedButton(
                            onClick = {
                                runCatching {
                                    context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(img.page)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                                }
                            },
                            shapes = ButtonDefaults.shapes(),
                        ) {
                            Icon(Icons.Rounded.OpenInBrowser, null, Modifier.size(ButtonDefaults.IconSize))
                            Spacer(Modifier.size(ButtonDefaults.IconSpacing))
                            Text("Source")
                        }
                    }
                    Button(onClick = { vm.saveWebImage(img) }, enabled = b != null, shapes = ButtonDefaults.shapes()) {
                        Icon(Icons.Rounded.Download, null, Modifier.size(ButtonDefaults.IconSize))
                        Spacer(Modifier.size(ButtonDefaults.IconSpacing))
                        Text("Save")
                    }
                }
            }
        }
    }
}
