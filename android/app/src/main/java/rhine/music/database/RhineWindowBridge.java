package rhine.music.database;

/** Activity lifecycle -> Qt window bridge for in-process Android resumes. */
public final class RhineWindowBridge {
    private RhineWindowBridge() {}

    public static native void resume();
}
