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
    override fun onCreate(savedInstanceState: Bundle?) {
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_FULL_USER
        // A previous embedded run could have exported this process-wide flag.
        // FullMode must take the normal Qt application path.
        clearEmbeddedFlag()
        ModeLaunchSession.attach(this, RhineMode.FULL)
        super.onCreate(savedInstanceState)
        RhineWindowBridge.configureWindow(this)
    }

    override fun onResume() {
        super.onResume()
        RhineWindowBridge.configureWindow(this)
        try {
            RhineWindowBridge.resume()
        } catch (_: Throwable) {
            // The native window is not registered yet during the first resume.
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        RhineWindowBridge.refreshDisplayMetrics()
    }

    override fun onDestroy() {
        ModeLaunchSession.detach(this)
        super.onDestroy()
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
