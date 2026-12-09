package com.mossapps.flick

import android.content.Context

/** JNI façade for Flick's Android ndk-context initialization export. */
class FlickEngine {
    external fun nativeInitRustAndroidContext(context: Context): Boolean

    fun initialize(context: Context): Boolean {
        return nativeInitRustAndroidContext(context.applicationContext)
    }
}
