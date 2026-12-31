/*
 * Two of the image's HALs with the phone behind them, instead of its examples
 * that do nothing: the vibrator and the backlight (in StubService's process;
 * nzygote no longer starts the others, the app patches them out). To the app:
 *
 *   vibrate MS AMPLITUDE   AMPLITUDE 1..255
 *   effect ID              VibrationEffect's EFFECT_ constants
 *   still                  stop
 *   light 0..255           the backlight, once someone changes it: what Android
 *                          17 starts with isn't the phone's, and stays unsaid
 *
 * Version 1 or 2 of the interfaces: system_server asks newer calls only of
 * newer versions.
 */
package nmode;

import android.os.IBinder;
import android.os.Parcel;
import android.os.ServiceManager;
import android.os.SystemClock;
import android.os.SystemProperties;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;

final class PhoneHals {
    private static final String VIBRATOR = "android.hardware.vibrator.IVibrator";
    private static final String MANAGER = "android.hardware.vibrator.IVibratorManager";
    private static final String CALLBACK = "android.hardware.vibrator.IVibratorCallback";
    private static final String LIGHTS = "android.hardware.light.ILights";

    static void start() {
        Link link = new Link("nphone-hal", l -> {});
        Vibrator v = new Vibrator(link);
        ServiceManager.addService(VIBRATOR + "/default", v);
        ServiceManager.addService(MANAGER + "/default", new Manager(v));
        ServiceManager.addService(LIGHTS + "/default", new Lights(link));
    }

    private abstract static class Hal extends StubService {
        private final int mVersion;

        Hal(String descriptor, int version) {
            super(descriptor);
            mVersion = version;
        }

        /** The reply after "no exception"; false: a call we don't have. */
        abstract boolean call(int code, Parcel data, Parcel reply);

        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
            if (code > 0x00ffffff) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(mDescriptor);
            if (reply != null) reply.writeNoException();
            if (code == 0x00ffffff) {
                reply.writeInt(mVersion);
            } else if (code == 0x00fffffe) {
                reply.writeString("notfrozen");
            } else {
                return call(code, data, reply);
            }
            return true;
        }
    }

    private static final class Manager extends Hal {
        private final Vibrator mVibrator;

        Manager(Vibrator v) {
            super(MANAGER, 2);
            mVibrator = v;
        }

        @Override
        boolean call(int code, Parcel data, Parcel reply) {
            switch (code) {
                case 1: reply.writeInt(0); return true;  // getCapabilities
                case 2:  // getVibratorIds
                    reply.writeInt(1);
                    reply.writeInt(0);
                    return true;
                case 3: reply.writeStrongBinder(mVibrator); return true;  // getVibrator
                case 6: return true;  // cancelSynced
                default: return false;
            }
        }
    }

    private static final class Vibrator extends Hal {
        private static final int CAP_ON_CALLBACK = 1, CAP_PERFORM_CALLBACK = 2, CAP_AMPLITUDE_CONTROL = 4;
        // The HAL's effects: click, double click, tick, thud, pop, heavy click,
        // texture tick; VibrationEffect's nearest and how long they take (ms)
        private static final int[] EFFECTS = {0, 1, 2, 3, 4, 5, 21};
        private static final int[] PHONE = {0, 1, 2, 5, 0, 5, 2};
        private static final int[] TAKES = {12, 150, 8, 20, 12, 20, 8};

        private final Link mLink;
        private final ScheduledExecutorService mTimer = Executors.newSingleThreadScheduledExecutor(r -> {
            Thread t = new Thread(r, "nvibrator");
            t.setDaemon(true);
            return t;
        });
        private ScheduledFuture<?> mEnd;
        private int mAmplitude = 255;
        private long mUntil;  // elapsed ms: when the vibration under way ends

        Vibrator(Link link) {
            super(VIBRATOR, 2);
            mLink = link;
        }

        @Override
        synchronized boolean call(int code, Parcel data, Parcel reply) {
            switch (code) {
                case 1:  // getCapabilities
                    reply.writeInt(CAP_ON_CALLBACK | CAP_PERFORM_CALLBACK | CAP_AMPLITUDE_CONTROL);
                    return true;
                case 2:  // off
                    if (mEnd != null) mEnd.cancel(false);
                    // (not after an effect: Android 17 says "off" after each, and
                    // the phone's may take a little longer than ours)
                    if (mUntil > SystemClock.elapsedRealtime()) mLink.send("still");
                    mUntil = 0;
                    return true;
                case 3: {  // on
                    int ms = data.readInt();
                    mUntil = SystemClock.elapsedRealtime() + ms;
                    mLink.send("vibrate " + ms + " " + mAmplitude);
                    end(ms, data.readStrongBinder());
                    return true;
                }
                case 4: {  // perform
                    int effect = data.readInt();
                    mUntil = 0;
                    data.readInt();  // strength
                    IBinder cb = data.readStrongBinder();
                    for (int i = 0; i < EFFECTS.length; i++) {
                        if (EFFECTS[i] != effect) continue;
                        mLink.send("effect " + PHONE[i]);
                        end(TAKES[i], cb);
                        reply.writeInt(TAKES[i]);
                        return true;
                    }
                    return false;
                }
                case 5:  // getSupportedEffects
                    reply.writeInt(EFFECTS.length);
                    for (int e : EFFECTS) reply.writeInt(e);
                    return true;
                case 6: {  // setAmplitude: also of the vibration under way
                    int before = mAmplitude;
                    mAmplitude = Math.max(1, Math.min(255, Math.round(Float.intBitsToFloat(data.readInt()) * 255)));
                    long left = mUntil - SystemClock.elapsedRealtime();
                    if (left > 0 && mAmplitude != before) mLink.send("vibrate " + left + " " + mAmplitude);
                    return true;
                }
                case 13:  // getSupportedAlwaysOnEffects
                case 10:  // getSupportedPrimitives
                    reply.writeInt(0);
                    return true;
                default: return false;
            }
        }

        private void end(int ms, IBinder cb) {
            if (mEnd != null) mEnd.cancel(false);
            mEnd = cb == null ? null : mTimer.schedule(() -> {
                Parcel p = Parcel.obtain();
                try {
                    p.writeInterfaceToken(CALLBACK);
                    cb.transact(1, p, null, IBinder.FLAG_ONEWAY);  // onComplete
                } catch (Exception e) {
                    // system_server went away
                } finally {
                    p.recycle();
                }
            }, ms, TimeUnit.MILLISECONDS);
        }
    }

    private static final class Lights extends Hal {
        private static final long SETTLE_MS = 15000;  // after boot: its own first values

        private final Link mLink;
        private volatile boolean mSettled;
        private int mLast = -1;

        Lights(Link link) {
            super(LIGHTS, 1);
            mLink = link;
            Thread t = new Thread(() -> {
                while (!SystemProperties.get("sys.boot_completed").equals("1")) SystemClock.sleep(1000);
                SystemClock.sleep(SETTLE_MS);
                mSettled = true;
            }, "nlight");
            t.setDaemon(true);
            t.start();
        }

        @Override
        synchronized boolean call(int code, Parcel data, Parcel reply) {
            switch (code) {
                case 1:  // setLightState(id, HwLightState): the only light, 0
                    data.readInt();
                    data.readInt();  // there is a state
                    data.readInt();  // its size
                    light(data.readInt() & 0xff);
                    return true;
                case 2: {  // getLights: the backlight
                    reply.writeInt(1);
                    reply.writeInt(1);
                    reply.writeInt(16);
                    reply.writeInt(0);  // id
                    reply.writeInt(0);  // ordinal
                    reply.writeInt(0);  // LightType.BACKLIGHT
                    return true;
                }
                default: return false;
            }
        }

        private void light(int v) {
            if (v == 0) return;  // the screen off: NInput has it on again
            boolean same = v == mLast;
            mLast = v;
            if (same || !mSettled) return;
            mLink.send("light " + v);
        }
    }

    private PhoneHals() {}
}
