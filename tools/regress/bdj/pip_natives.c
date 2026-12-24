/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The natives of org.videolan.Libbluray that PipTest.java needs, in the place of libbluray's: the registers, and
 * what the player would be told, kept in registers that no disc has (100: the calls of setPiPClipN() and the last
 * one; 110: those of setAudioGainN(); 120: those of controlPiPN()), and what it would tell (122: the time of the one with
 * a clock of its own; 123: whether it is shown at other speeds). What the classes log is left out. */
#include <jni.h>

static jint reg[128];

JNIEXPORT jint JNICALL Java_org_videolan_Libbluray_readRegN(JNIEnv *env, jclass cls, jlong np, jint is_psr, jint num)
{
    (void)env, (void)cls, (void)np;
    return is_psr && num >= 0 && num < 128 ? reg[num] : 0;
}

JNIEXPORT jint JNICALL Java_org_videolan_Libbluray_writeRegN(JNIEnv *env, jclass cls, jlong np, jint is_psr, jint num,
                                                              jint value, jint mask)
{
    (void)env, (void)cls, (void)np;
    if (is_psr && num >= 0 && num < 128)
        reg[num] = (reg[num] & ~mask) | (value & mask);
    return 0;
}

JNIEXPORT void JNICALL Java_org_videolan_Libbluray_setPiPClipN(JNIEnv *env, jclass cls, jlong np, jint x, jint y,
                                                                jint w, jint h)
{
    (void)env, (void)cls, (void)np;
    ++reg[100];
    reg[101] = x, reg[102] = y, reg[103] = w, reg[104] = h;
}

JNIEXPORT void JNICALL Java_org_videolan_Libbluray_setAudioGainN(JNIEnv *env, jclass cls, jlong np, jint gain,
                                                                  jint attenuation)
{
    (void)env, (void)cls, (void)np;
    ++reg[110];
    reg[111] = gain, reg[112] = attenuation;
}

JNIEXPORT void JNICALL Java_org_videolan_Libbluray_controlPiPN(JNIEnv *env, jclass cls, jlong np, jint control)
{
    (void)env, (void)cls, (void)np;
    ++reg[120];
    reg[121] = control;
}

JNIEXPORT jlong JNICALL Java_org_videolan_Libbluray_tellPiPTimeN(JNIEnv *env, jclass cls, jlong np)
{
    (void)env, (void)cls, (void)np;
    return reg[122];
}

JNIEXPORT jboolean JNICALL Java_org_videolan_Libbluray_isPiPInTrickPlayN(JNIEnv *env, jclass cls, jlong np)
{
    (void)env, (void)cls, (void)np;
    return reg[123] ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_org_videolan_Logger_logN(JNIEnv *env, jclass cls, jboolean error, jstring file, jint line,
                                                      jstring msg)
{
    (void)env, (void)cls, (void)error, (void)file, (void)line, (void)msg;
}
