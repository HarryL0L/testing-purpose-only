/*
 * Ends the boot animation. WindowManager asks it to stop
 * (service.bootanim.exit=1) once the first screen is drawn, and unlocks user 0
 * when its process is gone, or after 30 seconds. It never went: after its last
 * frame it closes its binder driver to wake its own threads (stopProcess),
 * which nbinder's sockets don't do, and "Phone is starting..." stayed for the
 * full 30 seconds. It is stopped here instead (ctl.stop: nprops).
 */
package nmode;

import android.os.SystemClock;
import android.os.SystemProperties;

final class BootAnim extends Thread {
    BootAnim() {
        super("nbootanim");
        setDaemon(true);
    }

    @Override
    public void run() {
        while (true) {
            boolean stop = "1".equals(SystemProperties.get("service.bootanim.exit"));
            if (stop && "running".equals(SystemProperties.get("init.svc.bootanim"))) {
                SystemClock.sleep(300);  // its last frame
                SystemProperties.set("ctl.stop", "bootanim");
            }
            // once up, only for a restart of the framework
            SystemClock.sleep(stop ? 3000 : 200);
        }
    }
}
