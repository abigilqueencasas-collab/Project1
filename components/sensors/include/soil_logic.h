#pragma once

/*
 * Calibrate the two knob endpoints with the serial monitor. Set DRY_ADC to
 * the raw count at the dry end and WET_ADC to the count at the wet end.
 * Defaults assume the wiper is connected to GPIO34 and 0 maps to wet.
 */
#define POT_DRY_ADC 4095
#define POT_WET_ADC 0
#define POT_SAMPLES 31
#define POT_TOLERANCE 64
#define POT_MIN_AGREE 24

#if POT_DRY_ADC == POT_WET_ADC
#error "Dry and wet ADC calibration points must differ"
#endif

/* Only average samples close to this batch's median. Never mix positions. */
static inline int soil_filtered_raw(int samples[POT_SAMPLES])
{
    for (int i = 1; i < POT_SAMPLES; ++i) {
        int value = samples[i];
        int j = i;
        while (j > 0 && samples[j - 1] > value) {
            samples[j] = samples[j - 1];
            --j;
        }
        samples[j] = value;
    }

    int median = samples[POT_SAMPLES / 2];
    int count = 0, sum = 0;
    for (int i = 0; i < POT_SAMPLES; ++i) {
        int delta = samples[i] - median;
        if (delta >= -POT_TOLERANCE && delta <= POT_TOLERANCE) {
            sum += samples[i];
            ++count;
        }
    }
    return count >= POT_MIN_AGREE ? (sum + count / 2) / count : -1;
}

static inline float soil_percent(int raw)
{
    float percent = 100.0f * (float)(POT_DRY_ADC - raw) /
                    (float)(POT_DRY_ADC - POT_WET_ADC);
    if (percent <= 0.0f) return 0.0f;
    if (percent > 100.0f) return 100.0f;
    return percent;
}
