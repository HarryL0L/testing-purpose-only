# chipcheck

What the security chip signs about the system that started the phone (key
attestation): bootloader, Android version, the app that asked. In Termux:

    mkdir -p ~/android/chipcheck && cd ~/android/chipcheck
    curl -fLO https://raw.githubusercontent.com/HarryL0L/testing-purpose-only/native-android17/native/tools/chipcheck/chipcheck.jar
    env -u LD_PRELOAD -u LD_LIBRARY_PATH CLASSPATH=$PWD/chipcheck.jar /system/bin/app_process / ChipCheck

It also signs words of ours (which proves only which key signed them) and locks a
secret with a key that stays in the chip. It makes two keys and deletes them. No serial number or
other identifier is printed, and nothing is sent anywhere. chipcheck.jar is
ChipCheck.java through javac and d8 (--min-api 33).
