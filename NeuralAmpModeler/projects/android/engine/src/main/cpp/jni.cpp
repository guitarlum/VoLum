#include "aaudio_host.h"
#include "engine.h"
#include "volum_engine.h"

#include <jni.h>

#include <algorithm>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace
{
struct NativeHandle
{
  std::unique_ptr<volum::android::engine::VoLumDspEngine> engine;
  std::unique_ptr<volum::android::engine::AAudioHost> audio;
};

std::string Utf8(JNIEnv* env, jstring value)
{
  if (!value)
    return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr)
    return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(value, chars);
  return out;
}

NativeHandle* FromHandle(jlong handle)
{
  return reinterpret_cast<NativeHandle*>(handle);
}
} // namespace

extern "C" JNIEXPORT jstring JNICALL Java_com_volum_engine_NativeEngine_render(JNIEnv* env, jobject, jstring input,
                                                                               jstring rig, jstring output)
{
  try
  {
    const auto result = volum::android::engine::RenderFixedChain(Utf8(env, input), Utf8(env, rig), Utf8(env, output));
    return env->NewStringUTF(volum::android::engine::ResultJson(result).c_str());
  }
  catch (const std::exception& error)
  {
    env->ThrowNew(env->FindClass("java/lang/RuntimeException"), error.what());
    return nullptr;
  }
}

extern "C" JNIEXPORT jlong JNICALL Java_com_volum_engine_NativeEngine_nativeCreate(JNIEnv* env, jobject,
                                                                                   jstring rigsRoot)
{
  try
  {
    auto* h = new NativeHandle();
    h->engine = std::make_unique<volum::android::engine::VoLumDspEngine>(Utf8(env, rigsRoot));
    h->audio = std::make_unique<volum::android::engine::AAudioHost>(*h->engine);
    return reinterpret_cast<jlong>(h);
  }
  catch (const std::exception& error)
  {
    env->ThrowNew(env->FindClass("java/lang/RuntimeException"), error.what());
    return 0;
  }
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeDestroy(JNIEnv*, jobject, jlong handle)
{
  auto* h = FromHandle(handle);
  if (!h)
    return;
  if (h->audio)
    h->audio->Stop();
  delete h;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_volum_engine_NativeEngine_nativeStartAudio(
  JNIEnv*, jobject, jlong handle, jint inputDeviceId, jint outputDeviceId, jint sampleRate, jint bufferFrames,
  jboolean enableInput, jint inputChannelIndex)
{
  auto* h = FromHandle(handle);
  if (!h || !h->audio)
    return JNI_FALSE;
  return h->audio->Start(
           inputDeviceId, outputDeviceId, sampleRate, bufferFrames, enableInput == JNI_TRUE, inputChannelIndex)
           ? JNI_TRUE
           : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeStopAudio(JNIEnv*, jobject, jlong handle)
{
  auto* h = FromHandle(handle);
  if (h && h->audio)
    h->audio->Stop();
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeSyncParams(
  JNIEnv* env, jobject, jlong handle, jdoubleArray paramsArray, jdoubleArray irShapingArray, jboolean mainIrEnabled,
  jboolean supportIrEnabled, jint outputMode, jboolean calibrateInput, jdouble calibrationDbu, jboolean tunerOpen,
  jboolean lite, jboolean metroOn, jdouble metroBpm, jdouble metroVolume, jint metroTimeSig, jboolean inputMuted)
{
  auto* h = FromHandle(handle);
  if (!h || !h->engine || !paramsArray)
    return;

  volum::android::engine::EngineSnapshot snap{};
  const jsize len = env->GetArrayLength(paramsArray);
  const size_t copyCount = std::min<size_t>(static_cast<size_t>(std::max<jsize>(0, len)), snap.params.size());
  if (copyCount > 0)
  {
    jdouble* elems = env->GetDoubleArrayElements(paramsArray, nullptr);
    if (elems)
    {
      for (size_t i = 0; i < copyCount; ++i)
        snap.params[i] = elems[i];
      env->ReleaseDoubleArrayElements(paramsArray, elems, JNI_ABORT);
    }
  }

  if (irShapingArray && env->GetArrayLength(irShapingArray) >= 6)
  {
    jdouble* ir = env->GetDoubleArrayElements(irShapingArray, nullptr);
    if (ir)
    {
      snap.mainIrLevelDb = ir[0];
      snap.mainIrLowCutHz = ir[1];
      snap.mainIrHighCutHz = ir[2];
      snap.supportIrLevelDb = ir[3];
      snap.supportIrLowCutHz = ir[4];
      snap.supportIrHighCutHz = ir[5];
      env->ReleaseDoubleArrayElements(irShapingArray, ir, JNI_ABORT);
    }
  }

  snap.mainIrEnabled = (mainIrEnabled == JNI_TRUE);
  snap.supportIrEnabled = (supportIrEnabled == JNI_TRUE);
  snap.outputMode = static_cast<int>(outputMode);
  snap.calibrateInput = (calibrateInput == JNI_TRUE);
  snap.calibrationDbu = calibrationDbu;
  snap.tunerOpen = (tunerOpen == JNI_TRUE);
  snap.lite = (lite == JNI_TRUE);
  snap.metronomeOn = (metroOn == JNI_TRUE);
  snap.metronomeBpm = metroBpm;
  snap.metronomeVolume = metroVolume;
  snap.metronomeTimeSig = metroTimeSig;
  snap.inputMuted = (inputMuted == JNI_TRUE);
  h->engine->SyncParams(snap);
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeLoadRig(
  JNIEnv* env, jobject, jlong handle, jstring mainNam, jstring mainIr, jstring supportNam, jstring supportIr,
  jstring preNam1, jstring preNam2, jboolean lite, jboolean immediate)
{
  auto* h = FromHandle(handle);
  if (!h || !h->engine)
    return;
  volum::android::engine::RigLoadRequest req;
  req.mainNamPath = Utf8(env, mainNam);
  req.mainIrPath = Utf8(env, mainIr);
  req.supportNamPath = Utf8(env, supportNam);
  req.supportIrPath = Utf8(env, supportIr);
  req.preNam1Path = Utf8(env, preNam1);
  req.preNam2Path = Utf8(env, preNam2);
  req.lite = (lite == JNI_TRUE);
  req.sampleRate = h->engine->SampleRate();
  req.blockSize = h->engine->MaxBlockSize();
  if (immediate == JNI_TRUE)
    h->engine->LoadRigImmediate(req);
  else
    h->engine->RequestRigLoad(req);
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeSetTestInputTone(JNIEnv*, jobject,
                                                                                            jlong handle,
                                                                                            jdouble freqHz,
                                                                                            jdouble amplitude)
{
  auto* h = FromHandle(handle);
  if (h && h->engine)
    h->engine->SetTestInputTone(freqHz, amplitude);
}

extern "C" JNIEXPORT void JNICALL Java_com_volum_engine_NativeEngine_nativeProcessOffline(
  JNIEnv* env, jobject, jlong handle, jfloatArray inMono, jfloatArray outLeft, jfloatArray outRight)
{
  auto* h = FromHandle(handle);
  if (!h || !h->engine || !inMono || !outLeft || !outRight)
    return;
  const int n = std::min({env->GetArrayLength(inMono), env->GetArrayLength(outLeft), env->GetArrayLength(outRight)});
  if (n <= 0)
    return;
  jfloat* inPtr = env->GetFloatArrayElements(inMono, nullptr);
  jfloat* lPtr = env->GetFloatArrayElements(outLeft, nullptr);
  jfloat* rPtr = env->GetFloatArrayElements(outRight, nullptr);
  if (inPtr && lPtr && rPtr)
    h->engine->ProcessStereoBlock(inPtr, lPtr, rPtr, n);
  if (inPtr)
    env->ReleaseFloatArrayElements(inMono, inPtr, JNI_ABORT);
  if (lPtr)
    env->ReleaseFloatArrayElements(outLeft, lPtr, 0);
  if (rPtr)
    env->ReleaseFloatArrayElements(outRight, rPtr, 0);
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_com_volum_engine_NativeEngine_nativeReadTelemetry(
  JNIEnv* env, jobject, jlong handle, jdoubleArray outDoubles, jlongArray outLongs)
{
  auto* h = FromHandle(handle);
  if (!h || !h->engine)
    return nullptr;

  const auto tel = h->engine->ReadTelemetry();
  const auto stats = h->audio ? h->audio->Stats() : volum::android::engine::AudioHostStats{};

  if (outDoubles && env->GetArrayLength(outDoubles) >= 7)
  {
    jdouble d[7] = {tel.inDb, tel.outLeftDb, tel.outRightDb, tel.energy, tel.tunerHz, tel.tunerCents, tel.beatPhase};
    env->SetDoubleArrayRegion(outDoubles, 0, 7, d);
  }
  if (outLongs && env->GetArrayLength(outLongs) >= 12)
  {
    jlong l[12] = {
      tel.pickAgeMs,
      static_cast<jlong>(tel.tunerOctave),
      tel.tunerValid ? 1L : 0L,
      static_cast<jlong>(tel.beat),
      tel.muted ? 1L : 0L,
      tel.framesProcessed,
      stats.running ? 1L : 0L,
      stats.inputOpen ? 1L : 0L,
      stats.disconnected ? 1L : 0L,
      static_cast<jlong>(stats.sampleRate),
      static_cast<jlong>(stats.framesPerBurst),
      static_cast<jlong>(stats.xrunCount),
    };
    env->SetLongArrayRegion(outLongs, 0, 12, l);
  }

  jclass strClass = env->FindClass("java/lang/String");
  jobjectArray strs = env->NewObjectArray(2, strClass, nullptr);
  env->SetObjectArrayElement(strs, 0, env->NewStringUTF(tel.tunerNote.c_str()));
  env->SetObjectArrayElement(strs, 1, env->NewStringUTF(tel.loadedMainModel.c_str()));
  return strs;
}
