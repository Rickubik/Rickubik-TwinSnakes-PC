package io.github.rickubik.mgstt;

/** What src/android/start.cpp does before the game's own library is there. */
final class Native {
    static {
        System.loadLibrary("mgstt_start");
    }

    private Native() {}

    /** "GGSEA4 1" (the edition and the disc), or "?" and why it will not do. The path, or "fd:" and an open file. */
    static native String identify(String path);

    /** Loads a library at the address save states count on; null, or what went wrong. */
    static native String load(String library);

    /** The game's environment, set from its own side: under an ARM translation Java's is another one. */
    static native void environment(String name, String value);
}
