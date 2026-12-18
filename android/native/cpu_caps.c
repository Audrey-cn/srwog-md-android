// SPDX-License-Identifier: GPL-2.0-or-later
// Android exposes the intersection of features usable on all schedulable cores.
#include <jni.h>
#include <sys/auxv.h>
#include <asm/hwcap.h>

JNIEXPORT jint JNICALL Java_dev_wie_ps4recomp_CpuRuntime_capabilities(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    unsigned long hw = getauxval(AT_HWCAP), hw2 = getauxval(AT_HWCAP2);
    return (!!(hw & HWCAP_ATOMICS)) | (!!(hw & HWCAP_LRCPC) << 1)
        | (!!(hw & HWCAP_ILRCPC) << 2) | (!!(hw & HWCAP_FLAGM) << 3)
        | (!!(hw2 & HWCAP2_FLAGM2) << 4);
}
