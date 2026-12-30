package io.github.harryl0l.a17.update;

import android.app.Activity;
import android.os.Bundle;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;

/**
 * Settings > System > System updates, in Android 17: asks the app on the phone
 * (RuntimeService.watchPower) to open its updater, by a file both can see.
 */
public final class UpdateActivity extends Activity {
    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        try {
            new File("/data/local/tmp/nupdate").createNewFile();
        } catch (IOException e) {
            Toast.makeText(this, "Can't open the updater: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        finish();
    }
}
