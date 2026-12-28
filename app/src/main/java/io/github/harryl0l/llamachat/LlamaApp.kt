package io.github.harryl0l.llamachat

import android.app.Application
import android.content.Context
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner

/**
 * Holds the one [ChatViewModel], so the app and the assistant bar share the loaded model (several
 * GB: there is room for only one) and the chat.
 */
class LlamaApp : Application(), ViewModelStoreOwner {
    override val viewModelStore = ViewModelStore()

    companion object {
        fun chat(context: Context): ChatViewModel {
            val app = context.applicationContext as LlamaApp
            return ViewModelProvider(app, ViewModelProvider.AndroidViewModelFactory.getInstance(app))[ChatViewModel::class.java]
        }
    }
}
