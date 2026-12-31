// desktop screenshot ke liye nakli JNI (sirf compile ke liye)
#pragma once
#include <cstdint>
typedef int jint; typedef float jfloat; typedef unsigned char jboolean; typedef signed char jbyte; typedef int jsize;
struct _jo {}; typedef _jo* jobject; typedef _jo* jintArray; typedef _jo* jfloatArray; typedef _jo* jbyteArray;
struct JNIEnv {
    jsize GetArrayLength(_jo*) { return 0; }
    jfloatArray NewFloatArray(jsize) { return nullptr; }
    void GetIntArrayRegion(jintArray, int, int, jint*) {}
    void GetFloatArrayRegion(jfloatArray, int, int, jfloat*) {}
    void GetByteArrayRegion(jbyteArray, int, int, jbyte*) {}
    void SetFloatArrayRegion(jfloatArray, int, int, const jfloat*) {}
};
#define JNIEXPORT
#define JNICALL
