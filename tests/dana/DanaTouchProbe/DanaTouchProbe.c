#include "os3k.h"

/*
 * DanaTouchProbe: probe for the OS3K Dana interface 4 services of
 * os3k_dana.h (touch screen, Dana settings, wall clock).
 *
 * On focus it prints the interface version, the stored settings (pen on/off,
 * calibrated) and the date and time, then follows the pen: each line shows
 * the calibrated pixel and the raw ADC sample while the stylus touches the
 * screen. Any key ends the probe. It never writes the settings or the clock.
 */

#define PROBE_SAMPLES 12

APPLET_HEADER_BEGIN
    APPLET_ID(0xFF72)
    APPLET_FLAGS(APPLET_FLAG_DANA)
    APPLET_NAME("DanaTouchProbe")
    APPLET_INFO("OS3K Dana touch screen and clock probe")
    APPLET_VERSION(BETAWISE_VERSION_MAJOR, BETAWISE_VERSION_MINOR, BETAWISE_VERSION_REVISION)
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

static void RunProbe(void) {
    DanaSettings_t settings;
    DanaDateTime_t now;
    DanaTouch_t pixel, raw;
    char line[80];
    int32_t r;
    int shown = 0;

    ClearScreen();
    sprintf(line, "api=%ld\n", (long)DanaApiVersion());
    puts(line);
    r = DanaSettingsGet(&settings);
    if(r < 0) {
        sprintf(line, "settings=%ld\n", (long)r);
    } else {
        sprintf(line, "pen=%s calibrated=%d\n",
                (settings.flags & DANA_SET_PEN_OFF) ? "off" : "on", (int)settings.calibrated);
    }
    puts(line);
    r = DanaClockGet(&now);
    if(r < 0) {
        sprintf(line, "clock=%ld (not set)\n", (long)r);
    } else {
        sprintf(line, "clock=%04d-%02d-%02d %02d:%02d:%02d wd=%d\n", (int)now.year, (int)now.month,
                (int)now.day, (int)now.hour, (int)now.minute, (int)now.second, (int)now.weekday);
    }
    puts(line);
    puts("Touch the screen; any key ends.\n");

    while(!IsKeyReady()) {
        r = DanaTouchRead(&pixel);
        if(r == DANA_E_NO_PEN) {
            puts("pen=off (DANA_E_NO_PEN)\n");
            break;
        }
        if(r != 1 || DanaTouchReadRaw(&raw) != 1) {
            continue;
        }
        if(shown++ < PROBE_SAMPLES) {
            sprintf(line, "x=%d y=%d raw=%d,%d\n", (int)pixel.x, (int)pixel.y, (int)raw.x, (int)raw.y);
            puts(line);
        }
        while(DanaTouchRead(&pixel) == 1) {
        }
    }
    puts("END");
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* status) {
    (void)param;
    *status = 0;
    switch(message) {
        case MSG_SETFOCUS:
            RunProbe();
            break;
        default:
            break;
    }
}
