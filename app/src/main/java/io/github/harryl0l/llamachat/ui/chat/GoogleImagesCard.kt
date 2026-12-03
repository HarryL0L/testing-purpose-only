package io.github.harryl0l.llamachat.ui.chat

import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Fullscreen
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.core.view.drawToBitmap
import io.github.harryl0l.llamachat.ChatViewModel

/** Google Images for [query]: the images tab of Google's normal search page. */
private fun googleImagesUrl(query: String) = "https://www.google.com/search?udm=2&q=" + Uri.encode(query)

/** Google's own pages (search, images, sign-in consent) stay in the card; anything else opens in the browser. */
private fun isGoogle(uri: Uri): Boolean {
    val host = uri.host?.lowercase() ?: return false
    return host == "google.com" || host.endsWith(".google.com") || Regex("""(^|\.)google\.[a-z.]{2,6}$""").containsMatchIn(host) ||
        host.endsWith(".gstatic.com")
}

/**
 * A WebView showing Google's page, as a browser tab would. The app never reads the page; only the
 * user's own "Ask AI" takes a screenshot of what's on screen for the on-phone model.
 */
@SuppressLint("SetJavaScriptEnabled", "ClickableViewAccessibility")
private fun googleWebView(context: Context, url: String): WebView = WebView(context).apply {
    settings.javaScriptEnabled = true // Google Images needs it
    settings.domStorageEnabled = true
    settings.allowFileAccess = false
    settings.allowContentAccess = false
    webViewClient = object : WebViewClient() {
        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
            if (isGoogle(request.url)) return false
            // a result's website: the user's normal browser, not this card
            runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, request.url).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
            return true
        }
    }
    // no "save image" / "open in new tab" long-press menus: the card is for looking only
    setOnLongClickListener { true }
    isLongClickable = false
    // let the card scroll inside the chat list instead of the list stealing the gesture
    setOnTouchListener { v, _ -> v.parent?.requestDisallowInterceptTouchEvent(true); false }
    loadUrl(url)
}

/** The Google Images card in the chat: compact; "Full screen" to browse big; "Ask AI" for a suggestion. */
@Composable
fun GoogleImagesCard(query: String, vm: ChatViewModel) {
    var webView by remember { mutableStateOf<WebView?>(null) }
    var fullScreen by rememberSaveable { mutableStateOf(false) }
    Column(Modifier.fillMaxWidth().padding(start = 4.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(
            "Google Images · $query",
            style = MaterialTheme.typography.labelLarge,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            maxLines = 1, overflow = TextOverflow.Ellipsis,
            modifier = Modifier.padding(horizontal = 8.dp),
        )
        Surface(
            shape = RoundedCornerShape(20.dp),
            color = MaterialTheme.colorScheme.surfaceContainerHigh,
            modifier = Modifier.widthIn(max = 420.dp).fillMaxWidth().height(320.dp),
        ) {
            AndroidView(
                factory = { ctx -> googleWebView(ctx, googleImagesUrl(query)).also { webView = it } },
                modifier = Modifier.fillMaxSize().clip(RoundedCornerShape(20.dp)),
            )
        }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            AskAiButton(query, vm) { webView }
            OutlinedButton(onClick = { fullScreen = true }, shapes = ButtonDefaults.shapes()) {
                Icon(Icons.Rounded.Fullscreen, null, Modifier.size(ButtonDefaults.IconSize))
                Spacer(Modifier.size(ButtonDefaults.IconSpacing))
                Text("Full screen")
            }
        }
    }
    if (fullScreen) GoogleImagesFullScreen(query, vm) { fullScreen = false }
}

@Composable
private fun AskAiButton(query: String, vm: ChatViewModel, view: () -> WebView?) {
    FilledTonalButton(
        onClick = {
            val v = view() ?: return@FilledTonalButton
            // what's on screen right now (scroll first to have other results considered)
            runCatching { v.drawToBitmap() }.onSuccess { vm.suggestImage(query, it) }
        },
        enabled = vm.canSuggestImage,
        shapes = ButtonDefaults.shapes(),
    ) {
        Icon(Icons.Rounded.AutoAwesome, null, Modifier.size(ButtonDefaults.IconSize))
        Spacer(Modifier.size(ButtonDefaults.IconSpacing))
        Text("Ask AI")
    }
}

/** Google Images filling the screen; Close returns to the chat (where "Ask AI"'s answer appears). */
@Composable
private fun GoogleImagesFullScreen(query: String, vm: ChatViewModel, onClose: () -> Unit) {
    var webView by remember { mutableStateOf<WebView?>(null) }
    Dialog(onDismissRequest = onClose, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Surface(color = MaterialTheme.colorScheme.surface, modifier = Modifier.fillMaxSize()) {
            Column(Modifier.fillMaxSize().systemBarsPadding().padding(8.dp)) {
                AndroidView(
                    factory = { ctx -> googleWebView(ctx, googleImagesUrl(query)).also { webView = it } },
                    modifier = Modifier.fillMaxWidth().weight(1f).clip(RoundedCornerShape(16.dp)),
                )
                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.padding(top = 8.dp),
                ) {
                    AskAiButton(query, vm) { webView?.also { onClose() } }
                    OutlinedButton(onClick = onClose, shapes = ButtonDefaults.shapes()) {
                        Icon(Icons.Rounded.Close, null, Modifier.size(ButtonDefaults.IconSize))
                        Spacer(Modifier.size(ButtonDefaults.IconSpacing))
                        Text("Close")
                    }
                }
            }
        }
    }
}
