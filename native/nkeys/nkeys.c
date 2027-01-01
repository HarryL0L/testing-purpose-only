// nkeys: Android 17's keys, locked by the phone's security chip.
//
// The image's KeyMint (the software one) encrypts each key it hands out with a
// root key of sixteen zeros, the same in every copy of it: whoever has the files
// has the keys. This library, preloaded into KeyMint, stands between it and
// everyone who calls it, and encrypts those key blobs once more (AES-256-GCM)
// with a random secret. The app keeps that secret encrypted by a key that never
// leaves the phone's chip (KeyVault.java) and hands it over at each start, by the
// abstract socket "nkeys".
//
//   - A blob from before is given back to keystore2 as one to upgrade when it's
//     used, so it's replaced with a locked one (that's how KeyMint's own are).
//   - Without the secret everything is as it was, but locked blobs give an error
//     that says "the secure hardware doesn't answer", not "this key is broken".
//   - In use the keys are in KeyMint's memory: software, as before.
#define _GNU_SOURCE
#include <sys/prctl.h>
#include <dlfcn.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

// libbinder_ndk
typedef struct AIBinder AIBinder;
typedef struct AParcel AParcel;
typedef struct AStatus AStatus;
typedef struct AIBinder_Class AIBinder_Class;
typedef int32_t st;
typedef bool (*Allocator)(void* data, int32_t length, int8_t** out);
AIBinder_Class* AIBinder_Class_define(const char*, void* (*)(void*), void (*)(void*),
                                      st (*)(AIBinder*, uint32_t, const AParcel*, AParcel*));
AIBinder* AIBinder_new(const AIBinder_Class*, void*);
void AIBinder_markVintfStability(AIBinder*);
void AIBinder_incStrong(AIBinder*);
void AIBinder_decStrong(AIBinder*);
st AIBinder_prepareTransaction(AIBinder*, AParcel**);
st AIBinder_transact(AIBinder*, uint32_t, AParcel**, AParcel**, uint32_t);
void AParcel_delete(AParcel*);
int32_t AParcel_getDataPosition(const AParcel*);
st AParcel_setDataPosition(const AParcel*, int32_t);
int32_t AParcel_getDataSize(const AParcel*);
st AParcel_appendFrom(const AParcel* from, AParcel* to, int32_t start, int32_t size);
st AParcel_readInt32(const AParcel*, int32_t*);
st AParcel_writeInt32(AParcel*, int32_t);
st AParcel_readByteArray(const AParcel*, void*, Allocator);
st AParcel_writeByteArray(AParcel*, const int8_t*, int32_t);
st AParcel_readStatusHeader(const AParcel*, AStatus**);
st AParcel_writeStatusHeader(AParcel*, const AStatus*);
bool AStatus_isOk(const AStatus*);
AStatus* AStatus_fromServiceSpecificError(int32_t);
void AStatus_delete(AStatus*);
// liblog, libcrypto (BoringSSL)
int __android_log_print(int, const char*, const char*, ...);
typedef struct evp_aead_st EVP_AEAD;
typedef struct evp_aead_ctx_st EVP_AEAD_CTX;
const EVP_AEAD* EVP_aead_aes_256_gcm(void);
EVP_AEAD_CTX* EVP_AEAD_CTX_new(const EVP_AEAD*, const uint8_t*, size_t, size_t);
int EVP_AEAD_CTX_seal(const EVP_AEAD_CTX*, uint8_t*, size_t*, size_t, const uint8_t*, size_t,
                      const uint8_t*, size_t, const uint8_t*, size_t);
int EVP_AEAD_CTX_open(const EVP_AEAD_CTX*, uint8_t*, size_t*, size_t, const uint8_t*, size_t,
                      const uint8_t*, size_t, const uint8_t*, size_t);
int RAND_bytes(uint8_t*, size_t);

#define LOG(...) __android_log_print(4, "nkeys", __VA_ARGS__)
#define BAD (-22)
#define HEAD 8
#define NONCE 12
#define TAG 16
static const uint8_t kMagic[HEAD] = "A17KEY1";  // (KeyMint's own start with CBOR: 0x82)
enum {  // IKeyMintDevice, in the order of its .aidl
  GENERATE = 3, IMPORT = 4, IMPORT_WRAPPED = 5, UPGRADE = 6, DELETE = 7, BEGIN = 10,
  CONVERT = 13, CHARACTERISTICS = 14
};
enum { KEY_REQUIRES_UPGRADE = -62, INVALID_KEY_BLOB = -33, SECURE_HW_COMMUNICATION_FAILED = -49 };

static EVP_AEAD_CTX* g_lock;  // null: no secret

typedef struct { int8_t* p; int32_t n; } Blob;  // n -1: null

static bool Alloc(void* data, int32_t n, int8_t** out) {
  Blob* b = data;
  b->n = n;
  if (n < 0) return true;
  if (n > 1 << 20) return false;
  b->p = malloc(n ? n : 1);
  *out = b->p;
  return b->p != NULL;
}

static bool Locked(const Blob* b) { return b->n >= HEAD && !memcmp(b->p, kMagic, HEAD); }

// The blob as KeyMint made it. 0, or KeyMint's error.
static int Open(Blob* b) {
  if (!Locked(b)) return 0;
  if (!g_lock) return SECURE_HW_COMMUNICATION_FAILED;
  size_t n = 0, max = b->n - HEAD;
  int8_t* p = malloc(max + 1);
  const uint8_t* in = (const uint8_t*)b->p;
  if (!p || max < NONCE + TAG ||
      !EVP_AEAD_CTX_open(g_lock, (uint8_t*)p, &n, max, in + HEAD, NONCE, in + HEAD + NONCE,
                         max - NONCE, kMagic, HEAD)) {
    free(p);
    return INVALID_KEY_BLOB;
  }
  free(b->p);
  b->p = p;
  b->n = (int32_t)n;
  return 0;
}

static bool Lock(Blob* b) {
  if (!g_lock || b->n <= 0) return true;
  size_t n = 0, max = b->n + TAG;
  uint8_t* p = malloc(HEAD + NONCE + max);
  if (!p) return false;
  memcpy(p, kMagic, HEAD);
  if (!RAND_bytes(p + HEAD, NONCE) ||
      !EVP_AEAD_CTX_seal(g_lock, p + HEAD + NONCE, &n, max, p + HEAD, NONCE,
                         (const uint8_t*)b->p, b->n, kMagic, HEAD)) {
    free(p);
    return false;
  }
  free(b->p);
  b->p = (int8_t*)p;
  b->n = (int32_t)(HEAD + NONCE + n);
  return true;
}

static st Copy(const AParcel* from, AParcel* to, int32_t start, int32_t end) {
  return end < start ? BAD : end == start ? 0 : AParcel_appendFrom(from, to, start, end - start);
}

// Past a parcelable (its size is in front), or an array of them.
static st SkipParcelable(const AParcel* p) {
  int32_t there, size, at;
  if (AParcel_readInt32(p, &there)) return BAD;
  if (!there) return 0;
  at = AParcel_getDataPosition(p);
  if (AParcel_readInt32(p, &size) || size < 4 || size > AParcel_getDataSize(p) - at) return BAD;
  return AParcel_setDataPosition(p, at + size);
}

static st SkipArray(const AParcel* p) {
  int32_t n;
  if (AParcel_readInt32(p, &n)) return BAD;
  for (; n > 0; n--) if (SkipParcelable(p)) return BAD;
  return 0;
}

// The blob at from's position, opened, into to; from *start on, what's before it too.
static st PassBlob(const AParcel* from, AParcel* to, int32_t* start, Blob* b, int* error) {
  st s = Copy(from, to, *start, AParcel_getDataPosition(from));
  if (!s) s = AParcel_readByteArray(from, b, Alloc);
  if (s) return s;
  *start = AParcel_getDataPosition(from);
  return (*error = Open(b)) ? 0 : AParcel_writeByteArray(to, b->p, b->n);
}

// A parcelable whose first field is a blob, at from's position: opened on the way
// in, locked on the way out.
static st PassHolder(const AParcel* from, AParcel* to, int32_t* start, bool in, int* error) {
  int32_t there, size, at;
  if (AParcel_readInt32(from, &there)) return BAD;
  if (!there) return 0;
  at = AParcel_getDataPosition(from);
  if (AParcel_readInt32(from, &size) || size < 4 || size > AParcel_getDataSize(from) - at) return BAD;
  Blob b = {NULL, -1};
  st s = Copy(from, to, *start, at);
  int32_t to_at = AParcel_getDataPosition(to);
  if (!s) s = AParcel_writeInt32(to, 0);
  if (!s) s = AParcel_readByteArray(from, &b, Alloc);
  if (!s && in) *error = g_lock && b.n > 0 && !Locked(&b) ? KEY_REQUIRES_UPGRADE : Open(&b);
  if (!s && !in && !Lock(&b)) s = BAD;
  if (!s && !*error) {
    s = AParcel_writeByteArray(to, b.p, b.n);
    if (!s) s = Copy(from, to, AParcel_getDataPosition(from), at + size);
    int32_t end = AParcel_getDataPosition(to);
    if (!s) s = AParcel_setDataPosition(to, to_at);
    if (!s) s = AParcel_writeInt32(to, end - to_at);
    if (!s) s = AParcel_setDataPosition(to, end);
    if (!s) s = AParcel_setDataPosition(from, at + size);
    *start = at + size;
  }
  free(b.p);
  return s;
}

static st Error(AParcel* out, int error) {
  AStatus* e = AStatus_fromServiceSpecificError(error);
  st s = AParcel_writeStatusHeader(out, e);
  AStatus_delete(e);
  return s;
}

static st OnTransact(AIBinder* self, uint32_t code, const AParcel* in, AParcel* out) {
  extern void* AIBinder_getUserData(AIBinder*);
  AIBinder* inner = AIBinder_getUserData(self);
  AParcel *req = NULL, *rep = NULL;
  Blob b = {NULL, -1};
  bool old = false;
  int error = 0;
  int32_t from = AParcel_getDataPosition(in), skip;
  st s = AIBinder_prepareTransaction(inner, &req);
  if (s) return s;
  switch (code) {
    case GENERATE:
      if (!(s = SkipArray(in))) s = PassHolder(in, req, &from, true, &error);
      break;
    case IMPORT: {
      Blob data = {NULL, -1};
      if (!(s = SkipArray(in)) && !(s = AParcel_readInt32(in, &skip)) &&
          !(s = AParcel_readByteArray(in, &data, Alloc)))
        s = PassHolder(in, req, &from, true, &error);
      free(data.p);
      break;
    }
    case IMPORT_WRAPPED: {
      Blob data = {NULL, -1};
      if (!(s = AParcel_readByteArray(in, &data, Alloc))) s = PassBlob(in, req, &from, &b, &error);
      free(data.p);
      break;
    }
    case BEGIN:
      if ((s = AParcel_readInt32(in, &skip))) break;
      // fall through
    case UPGRADE: case DELETE: case CONVERT: case CHARACTERISTICS: {
      int32_t at = AParcel_getDataPosition(in);
      Blob look = {NULL, -1};
      if (!(s = AParcel_readByteArray(in, &look, Alloc))) s = AParcel_setDataPosition(in, at);
      old = look.n > 0 && !Locked(&look);
      free(look.p);
      if (s) break;
      if (code == BEGIN && old && g_lock) error = KEY_REQUIRES_UPGRADE;
      else s = PassBlob(in, req, &from, &b, &error);
      break;
    }
  }
  if (s || error) goto out;
  if ((s = Copy(in, req, from, AParcel_getDataSize(in)))) goto out;
  if ((s = AIBinder_transact(inner, code, &req, &rep, 0))) goto out;

  from = 0;
  if (code == GENERATE || code == IMPORT || code == IMPORT_WRAPPED || code == UPGRADE) {
    AStatus* status = NULL;
    if ((s = AParcel_readStatusHeader(rep, &status))) goto out;
    bool ok = AStatus_isOk(status);
    AStatus_delete(status);
    if (ok && code != UPGRADE) {
      s = PassHolder(rep, out, &from, false, &error);
    } else if (ok) {
      Blob n = {NULL, -1};
      s = Copy(rep, out, 0, AParcel_getDataPosition(rep));
      if (!s) s = AParcel_readByteArray(rep, &n, Alloc);
      from = AParcel_getDataPosition(rep);
      // KeyMint has nothing to change, but this one isn't locked yet
      if (!s && n.n <= 0 && old && g_lock) {
        free(n.p);
        n = b;
        b.p = NULL;
      }
      if (!s && !Lock(&n)) s = BAD;
      if (!s) s = AParcel_writeByteArray(out, n.p, n.n);
      free(n.p);
    }
  }
  if (!s) s = Copy(rep, out, from, AParcel_getDataSize(rep));
out:
  if (!s && error) s = Error(out, error);
  if (s) LOG("call %u: %d", code, s);
  free(b.p);
  if (req) AParcel_delete(req);
  if (rep) AParcel_delete(rep);
  return s;
}

static void* OnCreate(void* inner) { return inner; }
static void OnDestroy(void* inner) { AIBinder_decStrong(inner); }

// The app's secret: 32 bytes, once.
static void GetSecret(void) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  memcpy(a.sun_path + 1, "nkeys", 5);
  uint8_t key[32];
  size_t n = 0;
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (s < 0) return;
  // Abstract names are open to every app of the phone: only ours may answer (the
  // app checks us the same way). Asked from the kernel, as libc has virtual uids.
  struct { int pid; unsigned uid, gid; } peer = {0, ~0u, 0};
  socklen_t size = sizeof peer;
  if (!connect(s, (struct sockaddr*)&a, offsetof(struct sockaddr_un, sun_path) + 6) &&
      !syscall(__NR_getsockopt, s, SOL_SOCKET, SO_PEERCRED, &peer, &size) &&
      peer.uid == (unsigned)syscall(__NR_getuid)) {
    struct pollfd p = {s, POLLIN, 0};
    while (n < sizeof key && poll(&p, 1, 10000) > 0) {
      ssize_t r = read(s, key + n, sizeof key - n);
      if (r <= 0) break;
      n += r;
    }
  }
  close(s);
  if (n == sizeof key) g_lock = EVP_AEAD_CTX_new(EVP_aead_aes_256_gcm(), key, sizeof key, TAG);
  memset(key, 0, sizeof key);
  __asm__ volatile("" : : "r"(key) : "memory");  // (not optimized away)
}

// KeyMint registers itself: this in its place.
__attribute__((visibility("default")))
int32_t AServiceManager_addService(AIBinder* binder, const char* name) {
  static int32_t (*real)(AIBinder*, const char*);
  if (!real) real = (int32_t (*)(AIBinder*, const char*))dlsym(RTLD_NEXT, "AServiceManager_addService");
  static const char kName[] = "android.hardware.security.keymint.IKeyMintDevice";
  if (strncmp(name, kName, sizeof kName - 1) || name[sizeof kName - 1] != '/') return real(binder, name);
  GetSecret();
  LOG("%s", g_lock ? "keys are locked by the app's secret" : "no secret: keys as KeyMint makes them");
  AIBinder_incStrong(binder);
  AIBinder* mine = AIBinder_new(AIBinder_Class_define(kName, OnCreate, OnDestroy, OnTransact), binder);
  AIBinder_markVintfStability(mine);
  int32_t r = real(mine, name);
  AIBinder_decStrong(mine);
  return r;
}

// The secret and the opened keys are in this program's memory: closed to the other
// programs of its user, which to the kernel is all of Android 17 (as nguard).
__attribute__((constructor)) static void guard(void) { prctl(PR_SET_DUMPABLE, 0, 0, 0, 0); }
