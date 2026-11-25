#include "CEFBridge.h"
#include "../gui/gui.h"
#include "../vendor/raknet/RakClientInterface.h"
#include <jni.h>
#include <string>
#include <vector>
#include <cstring>
#include <android/log.h>

#define CEF_LOG(...) __android_log_print(ANDROID_LOG_INFO, "VoltsCEF", __VA_ARGS__)

namespace {
JavaVM* g_vm = nullptr;
jclass g_manager = nullptr;
jmethodID g_open = nullptr, g_close = nullptr, g_show = nullptr, g_hide = nullptr;
jmethodID g_url = nullptr, g_focus = nullptr, g_event = nullptr;
RakClientInterface* g_client = nullptr;\nextern UI* pUI;
constexpr unsigned short kPacketId = 252;

JNIEnv* envForThread(bool& attached) {
    attached = false;
    if (!g_vm) return nullptr;
    JNIEnv* env = nullptr;
    jint status = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
        attached = true;
    } else if (status != JNI_OK) return nullptr;
    return env;
}
void finishThread(bool attached) { if (attached && g_vm) g_vm->DetachCurrentThread(); }

template<typename Fn> void callJava(Fn fn) {
    bool attached = false; JNIEnv* env = envForThread(attached);
    if (env && g_manager) {
        fn(env);
        if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    }
    finishThread(attached);
}
void sendBytes(const std::vector<unsigned char>& bytes) {
    if (g_client && !bytes.empty())
        g_client->Send(reinterpret_cast<const char*>(bytes.data()), (int)bytes.size(), HIGH_PRIORITY, RELIABLE, 0);
}
template<typename T> void append(std::vector<unsigned char>& out, T value) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}
void sendRpc(unsigned int rpc, const std::vector<unsigned char>& payload = {}) {
    std::vector<unsigned char> out; out.reserve(6 + payload.size());
    append(out, kPacketId); append(out, rpc);
    out.insert(out.end(), payload.begin(), payload.end()); sendBytes(out);
}
bool readU16(const unsigned char*& p, const unsigned char* end, unsigned short& v) {
    if (end - p < 2) return false; std::memcpy(&v,p,2); p += 2; return true;
}
bool readString(const unsigned char*& p, const unsigned char* end, unsigned short n, std::string& s) {
    if (n > 8192 || end - p < n) return false; s.assign(reinterpret_cast<const char*>(p), n); p += n; return true;
}
}

void CefInitializeJava(JavaVM* vm, JNIEnv* env) {
    g_vm = vm;
    jclass local = env->FindClass("com/samp/cef/CefClientManager");
    if (!local) { env->ExceptionClear(); CEF_LOG("CefClientManager class not found"); return; }
    g_manager = (jclass)env->NewGlobalRef(local); env->DeleteLocalRef(local);
    g_open = env->GetStaticMethodID(g_manager,"staticOpenBrowser","(Ljava/lang/String;Z)V");
    g_close = env->GetStaticMethodID(g_manager,"staticCloseBrowser","()V");
    g_show = env->GetStaticMethodID(g_manager,"staticShowBrowser","()V");
    g_hide = env->GetStaticMethodID(g_manager,"staticHideBrowser","()V");
    g_url = env->GetStaticMethodID(g_manager,"staticSetBrowserUrl","(Ljava/lang/String;)V");
    g_focus = env->GetStaticMethodID(g_manager,"staticSetBrowserFocus","(Z)V");
    g_event = env->GetStaticMethodID(g_manager,"staticDispatchServerEvent","(Ljava/lang/String;Ljava/lang/String;)V");
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
}
void CefSetRakClient(RakClientInterface* client) { g_client = client; }
void CefSendLibraryInit() { sendRpc(8); }

void CefSendNativeEvent(const char* name, const char* data)
{
    if (!name || !data) return;
    const size_t nameLength = std::strlen(name);
    const size_t dataLength = std::strlen(data);
    if (nameLength > 65535 || dataLength > 65535) return;

    std::vector<unsigned char> payload;
    append(payload, (unsigned short)nameLength);
    payload.insert(payload.end(), name, name + nameLength);
    append(payload, (unsigned short)dataLength);
    payload.insert(payload.end(), data, data + dataLength);
    sendRpc(10, payload);
}


void CefHandlePacket(Packet* packet) {
    if (!packet || !packet->data || packet->length < 6) return;
    const unsigned char* p = packet->data; const unsigned char* end = p + packet->length;
    unsigned short packetId = 0; if (!readU16(p,end,packetId) || packetId != kPacketId) return;
    unsigned int rpc = 0; if (end-p < 4) return; std::memcpy(&rpc,p,4); p += 4;
    if (rpc == 1 || rpc == 5) {
        unsigned short n=0; std::string url;
        if (!readU16(p,end,n) || !readString(p,end,n,url)) return;
        callJava([&](JNIEnv* e){ jstring j=e->NewStringUTF(url.c_str()); if(rpc==1 && g_open)e->CallStaticVoidMethod(g_manager,g_open,j,(jboolean)true); else if(g_url)e->CallStaticVoidMethod(g_manager,g_url,j); e->DeleteLocalRef(j); });
    } else if (rpc == 2) {
        callJava([&](JNIEnv* e){ if(g_close)e->CallStaticVoidMethod(g_manager,g_close); });
    } else if (rpc == 3) {
        callJava([&](JNIEnv* e){ if(g_show)e->CallStaticVoidMethod(g_manager,g_show); });
    } else if (rpc == 4) {
        callJava([&](JNIEnv* e){ if(g_hide)e->CallStaticVoidMethod(g_manager,g_hide); });
    } else if (rpc == 6) {
        RakNet::BitStream bits(packet->data, packet->length, false);
        bits.IgnoreBits(48);
        bool focused = false;
        if (!bits.Read(focused)) return;
        callJava([&](JNIEnv* e){ if(g_focus)e->CallStaticVoidMethod(g_manager,g_focus,(jboolean)focused); });
    } else if (rpc == 7) {
        unsigned short nn=0,dn=0; std::string name,data;
        if(!readU16(p,end,nn)||!readString(p,end,nn,name)||!readU16(p,end,dn)||!readString(p,end,dn,data)) return;
        callJava([&](JNIEnv* e){ jstring jn=e->NewStringUTF(name.c_str()), jd=e->NewStringUTF(data.c_str()); if(g_event)e->CallStaticVoidMethod(g_manager,g_event,jn,jd); e->DeleteLocalRef(jn);e->DeleteLocalRef(jd); });
    } else if (rpc == 11) {
        unsigned short nn=0,dn=0; std::string name,data;
        if(!readU16(p,end,nn)||!readString(p,end,nn,name)||!readU16(p,end,dn)||!readString(p,end,dn,data)) return;
        if (name == "volts:wheelOptions" && pUI && pUI->buttonpanel())
            pUI->buttonpanel()->setWheelOptions(data);
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_samp_cef_CefClientManager_nativeBrowserInit(JNIEnv*,jclass,jboolean success,jint errorCode) {
    if (!g_client) return;
    RakNet::BitStream bits;
    bits.Write((unsigned short)kPacketId);
    bits.Write((unsigned int)9);
    bits.Write((bool)(success == JNI_TRUE));
    bits.Write((short)errorCode);
    g_client->Send(&bits, HIGH_PRIORITY, RELIABLE, 0);
}

extern "C" JNIEXPORT void JNICALL Java_com_samp_cef_CefClientManager_nativeSendEvent(JNIEnv* env,jclass,jstring name,jstring data) {
    if(!name||!data) return;
    const char* n=env->GetStringUTFChars(name,nullptr); const char* d=env->GetStringUTFChars(data,nullptr);
    if(!n||!d) { if(n)env->ReleaseStringUTFChars(name,n); if(d)env->ReleaseStringUTFChars(data,d); return; }
    size_t nl=strlen(n), dl=strlen(d);
    if(nl<=65535 && dl<=65535) { std::vector<unsigned char> payload; append(payload,(unsigned short)nl); payload.insert(payload.end(),n,n+nl); append(payload,(unsigned short)dl); payload.insert(payload.end(),d,d+dl); sendRpc(10,payload); }
    env->ReleaseStringUTFChars(name,n); env->ReleaseStringUTFChars(data,d);
}
extern "C" JNIEXPORT void JNICALL Java_com_nexion_online_SAMP_nativeInitializeCef(JNIEnv* env,jobject) {
    JavaVM* vm=nullptr; if(env->GetJavaVM(&vm)==JNI_OK) CefInitializeJava(vm,env);
}
