package rhine.music.database

import android.annotation.SuppressLint
import android.content.pm.ActivityInfo
import android.content.res.Configuration
import android.os.Bundle
import org.qtproject.qt.android.QtActivityBase

/**
 * FullMode host: Qt owns the window, HUD, 3D scene, playback and plugin runtime.
 *
 * This Activity never creates a Flutter engine or platform view. Flutter has
 * already completed its entry/selection job before this component starts.
 */
class MainActivity : QtActivityBase() {
    private var tabletLayout: Boolean? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        applyModeOrientation(resources.configuration)
        // A previous embedded run could have exported this process-wide flag.
        // FullMode must take the normal Qt application path.
        clearEmbeddedFlag()
        ModeLaunchSession.attach(this, RhineMode.FULL)
        super.onCreate(savedInstanceState)
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        applyModeOrientation(newConfig)
    }

    override fun onResume() {
        super.onResume()
        try {
            RhineWindowBridge.resume()
        } catch (_: Throwable) {
            // The native window is not registered yet during the first resume.
        }
    }

    override fun onDestroy() {
        ModeLaunchSession.detach(this)
        super.onDestroy()
    }

    /**
     * Match the iOS form-factor contract: phones stay upright, tablets use the
     * two landscape directions. The manifest opts this Activity out of
     * Android 16's large-screen orientation override so targetSdk 36 keeps
     * the requested form factor. Qt's responsive HUD still covers resize
     * transitions between the two categories.
     */
    private fun applyModeOrientation(configuration: Configuration) {
        val tablet = configuration.smallestScreenWidthDp >= 600
        if (tabletLayout == tablet) return
        tabletLayout = tablet
        requestedOrientation = if (tablet) {
            ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
        } else {
            ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        }
    }

    @SuppressLint("NewApi")
    private fun clearEmbeddedFlag() {
        try {
            android.system.Os.unsetenv("RHINE_QT_EMBEDDED")
        } catch (_: Throwable) {
            // The environment is only a guard; missing it must not block Qt.
        }
    }
}
