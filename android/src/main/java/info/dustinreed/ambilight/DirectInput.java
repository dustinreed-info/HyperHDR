package info.dustinreed.ambilight;

/** Colors that reach the lights without Android screen sharing. */
interface DirectInput {
    boolean available();
    int source();
    String status(boolean live);
}
