/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The player's side of S3dTest.java, in the place of libbluray's: the graphics plane as the player gets it, and how
 * many times. What the classes log is left out. */
#include <jni.h>
#include <string.h>

enum { W = 1920, H = 1080 };
static jint plane[W * H];
static jint frames;

static void graphic(JNIEnv *env, jclass cls, jlong np, jint width, jint height, jintArray rgb, jint x0, jint y0, jint x1,
                    jint y1)
{
    jint y;

    (void)cls, (void)np;
    if (!rgb || width != W || height != H) {
        memset(plane, 0, sizeof(plane));
        return;
    }
    ++frames;
    for (y = y0; y <= y1; ++y)
        (*env)->GetIntArrayRegion(env, rgb, y * W + x0, x1 - x0 + 1, plane + y * W + x0);
}

static void background(JNIEnv *env, jclass cls, jlong np, jint width, jint height, jintArray rgb)
{
    (void)env, (void)cls, (void)np, (void)width, (void)height, (void)rgb;
}

static void logged(JNIEnv *env, jclass cls, jboolean error, jstring file, jint line, jstring msg)
{
    (void)env, (void)cls, (void)error, (void)file, (void)line, (void)msg;
}

JNIEXPORT jint JNICALL Java_S3dTest_pixel(JNIEnv *env, jclass cls, jint x, jint y)
{
    (void)env, (void)cls;
    return plane[y * W + x];
}

JNIEXPORT jint JNICALL Java_S3dTest_frames(JNIEnv *env, jclass cls)
{
    (void)env, (void)cls;
    return frames;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    const JNINativeMethod player[] = { { "updateGraphicN", "(JII[IIIII)V", (void *)graphic },
                                       { "updateBackgroundN", "(JII[I)V", (void *)background } };
    const JNINativeMethod log[] = { { "logN", "(ZLjava/lang/String;ILjava/lang/String;)V", (void *)logged } };
    JNIEnv *env;

    (void)reserved;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_4) != JNI_OK ||
        (*env)->RegisterNatives(env, (*env)->FindClass(env, "org/videolan/Libbluray"), player, 2) ||
        (*env)->RegisterNatives(env, (*env)->FindClass(env, "org/videolan/Logger"), log, 1))
        return JNI_ERR;
    return JNI_VERSION_1_4;
}
