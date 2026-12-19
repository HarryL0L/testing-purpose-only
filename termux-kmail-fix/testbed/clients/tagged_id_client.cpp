// Opens a wallet the way the System Settings wallet page does (by name,
// synchronously, passing its window id), but with the kind of id a Wayland
// window has on Android: a heap pointer with a tag in the top byte, which is
// a negative number once it is sent as a qlonglong.
#include <KWallet>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <cstdio>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const WId id = static_cast<WId>(0xb40000704d5b2f20ULL);
    QElapsedTimer t;
    t.start();
    printf("[%6.1fs] settings: window id as kwalletd6 sees it: %lld\n", 0.0, static_cast<long long>(static_cast<qlonglong>(id)));
    fflush(stdout);
    KWallet::Wallet *w = KWallet::Wallet::openWallet(QStringLiteral("kdewallet"), id);
    printf("[%6.1fs] settings: RESULT: %s\n", t.elapsed() / 1000.0, w ? "OK, wallet opened" : "FAILED, openWallet returned nothing");
    fflush(stdout);
    return w ? 0 : 1;
}
