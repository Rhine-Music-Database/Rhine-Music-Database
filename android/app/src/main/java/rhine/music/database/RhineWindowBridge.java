package rhine.music.database;

import android.app.Activity;
import android.graphics.Color;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/** Activity lifecycle -> Qt window bridge for in-process Android resumes. */
public final class RhineWindowBridge {
    private RhineWindowBridge() {}

    public static native void resume();
    public static native void refreshDisplayMetrics();

    /** Android density after per-display overrides, for Qt's logical-DPI bridge. */
    public static float density(Activity activity) {
        if (activity == null) {
            return 0f;
        }
        return activity.getResources().getDisplayMetrics().density;
    }

    /**
     * Keep the normal Android system bars visible while letting Qt draw edge to edge.
     * This is called by both the Activity lifecycle and the native window owner because
     * Qt can restore fullscreen flags while recreating its surface.
     */
    public static void configureWindow(Activity activity) {
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(() -> configureWindowOnUi(activity));
    }

    private static void configureWindowOnUi(Activity activity) {
        final Window window = activity.getWindow();
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        window.clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            configureEdgeToEdge(window);
        } else {
            configureLegacyEdgeToEdge(window);
        }

        final View decor = window.getDecorView();
        decor.requestApplyInsets();
    }

    @SuppressWarnings("NewApi")
    private static void configureEdgeToEdge(Window window) {
        window.setDecorFitsSystemWindows(false);
        window.setStatusBarColor(Color.TRANSPARENT);
        window.setNavigationBarColor(Color.TRANSPARENT);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            window.setStatusBarContrastEnforced(false);
            window.setNavigationBarContrastEnforced(false);
        }

        final WindowInsetsController controller = window.getInsetsController();
        if (controller == null) {
            return;
        }
        controller.setSystemBarsAppearance(
                0,
                WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                        | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS);
        controller.show(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
    }

    @SuppressWarnings("Deprecation")
    private static void configureLegacyEdgeToEdge(Window window) {
        window.setStatusBarColor(Color.TRANSPARENT);
        window.setNavigationBarColor(Color.TRANSPARENT);
        window.getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }
}
