# How to display and configure a Fourier transform spectrogram?
Keywords: Spectrogram, FFT, Fast Fourier Transform, Short-Time Fourier Transform, STFT, Window, Frequency Resolution, Time Resolution, Color Map

The tutorial explains how to display a spectrogram resulting from a Fourier transform in order to highlight the spectral characteristics of a sound: how to create a Fourier transform analysis track with the SuperVP plugin, then how to adjust its analysis parameters and its graphical parameters to your needs.

The SuperVP plugin from the [Ircam Vamp Plugins](https://github.com/Ircam-Partiels/partiels/releases/latest "Download the Ircam Vamp Plugins") is required.

## Track Creation

- Select the group in which you want to create the spectrogram track, or create a new group (`Menu → Edit → Add New Group`).
- Display the new track panel (`Menu → Edit → Show New Panel Track`).
- Search for the *Fast Fourier Transform - Spectrogram* plugin and double-click on its name to create the track.
- Display the track properties window (`Menu → View → Show Track(s) Properties`) to access the analysis parameters and the graphical parameters.

The plugin is identified by `{"identifier": "ircamsvp:supervpspectrogramfft", "feature": "spectrogram"}`. The spectrogram is a vector track: it is created at the bottom of the group, behind the other tracks.

![Spectrogram track created with the Fast Fourier Transform - Spectrogram plugin, with its properties window](images/track-creation.jpg "The analysis parameters and the graphical parameters of the track")

## Analysis Parameters

The Fast Fourier Transform analysis of the SuperVP plugin offers four parameters that affect the representation of the sound: the window size, the window overlapping, the FFT oversampling, and the window type. The examples are spectrograms of a 44100 Hz audio file.

### Window Size

The window size defines the duration of the audio frames used for the analysis. This is the most important parameter, as it defines the precision of the analysis. The `"windowduration"` parameter defines the window in milliseconds, and its `"windowsize"` alias defines the same window in samples: set only one of them, preferably in the unit used by the user.

* Large window:
  * better frequency precision,
  * lower temporal precision.
* Small window:
  * better temporal precision,
  * lower frequency precision.

To separate two partials with a Hanning window, the window must last at least about 4 periods of their frequency difference (for instance 40 ms to separate partials 100 Hz apart, more with a Blackman window).

![Spectrogram with a window size of 23.21 ms](images/spectrogram-default.jpg)
![Spectrogram with a window size of 46.42 ms](images/window-size-46ms.jpg)
![Spectrogram with a window size of 92.84 ms](images/window-size-93ms.jpg)

### Window Overlapping

The window overlapping defines how much the consecutive analysis frames overlap. The `"windowoverlapping"` parameter defines the overlapping factor (the values `0` to `4` correspond to 3, 4, 8, 16, and 32 times).

* High overlap:
  * more frames and denser time sampling,
  * smoother display of the temporal variations,
  * heavier computation.
* Low overlap:
  * lighter computation,
  * fewer frames and less temporal detail.

The overlapping doesn't change the temporal precision of each frame, which depends on the window size.

![Spectrogram with a window overlapping of 4x](images/spectrogram-default.jpg)
![Spectrogram with a window overlapping of 8x](images/window-overlapping-8x.jpg)
![Spectrogram with a window overlapping of 32x](images/window-overlapping-32x.jpg)

### FFT Oversampling

The FFT oversampling enlarges the analysis frames with zero-padding to increase the number of frequency bins. The `"fftoversampling"` parameter defines the oversampling factor (the values `0` to `3` correspond to 1, 2, 4, and 8 times).

* interpolates the spectrum and improves its appearance,
* does not improve the frequency precision, which depends on the window size, since the input information remains the same (it can even create artifacts in the spectrum),
* increases the computation and the size of the results.

![Spectrogram with an FFT oversampling of 1x](images/spectrogram-default.jpg)
![Spectrogram with an FFT oversampling of 2x](images/fft-oversampling-2x.jpg)
![Spectrogram with an FFT oversampling of 8x](images/fft-oversampling-8x.jpg)

### Window Type

The window type defines the function used as the amplitude envelope of the analysis frames. Each window has its own frequency response, characterized by the width of its main lobe (a narrow lobe is desired) and the amplitude of its side lobes (a low amplitude is desired), which affect the frequency precision and the spectral leakage (the energy spreading around the peaks). The `"windowtype"` parameter values are `0` (Blackman), `1` (Hanning), and `2` (Hamming).

* Blackman: the lowest spectral leakage but the widest peaks, best for clean spectral visualization and signals with a high dynamic range.
* Hanning: a balanced compromise, best for general audio analysis.
* Hamming: narrower peaks than Hanning, but more leakage far from the peaks, suitable to distinguish close frequencies of similar levels.

![Spectrogram with a Hanning window](images/spectrogram-default.jpg)
![Spectrogram with a Hamming window](images/window-type-hamming.jpg)
![Spectrogram with a Blackman window](images/window-type-blackman.jpg)

## Graphical Parameters

Spectrograms have two main graphical parameters that highlight the spectral characteristics of the sound: the color map and the value range.

### Color Map

The color map (the `colorMap` property) adapts the representation to vision impairments (protanopia, tritanopia, deuteranopia...), to the final medium (screen, poster, journal...), and to the other analyses displayed over the spectrogram (fundamental, partials, centroid...). Partiels offers twelve color maps:

* Parula: a smooth blue-green-yellow perceptually uniform color map, the default of MATLAB.
* Heat: a rainbow color map from blue to cyan, green, yellow, and red.
* Jet: a rainbow color map from dark blue to dark red, visually striking but not perceptually uniform, often used in legacy plotting.
* Turbo: an improved rainbow replacement for Jet, smoother and more readable, but not strictly perceptually uniform.
* Hot: a black-to-red-to-yellow-white gradient used to represent increasing intensity, as in thermal images.
* Gray: a grayscale color map that represents the intensity without color bias, suitable for print.
* Magma: a perceptually uniform black-to-purple-to-light-yellow color map.
* Inferno: a perceptually uniform black-to-purple-to-orange-to-yellow color map with a high contrast.
* Plasma: a perceptually uniform blue-to-purple-to-orange-to-yellow color map, vibrant even for the low values.
* Viridis: a perceptually uniform purple-to-blue-to-green-to-yellow color map, designed for accessibility.
* Cividis: a perceptually uniform blue-to-yellow color map, optimized for color vision deficiencies.
* Github: a light gray to dark green color map, as in the GitHub contribution graphs, suitable for light backgrounds.

![Spectrogram with the Gray color map](images/color-map-gray.jpg)
![Spectrogram with the Turbo color map](images/color-map-turbo.jpg)
![Spectrogram with the Inferno color map](images/color-map-inferno.jpg)

### Value Range

The value range (the `valueRange` property) defines the energies mapped to the color map, between -120 dB and 0 dB: the parts of the spectrum whose energy is below the low threshold are hidden, and the parts whose energy is above the high threshold are saturated.

* Increase the low threshold to hide the low-energy components.
* Decrease the high threshold to highlight the high-energy components.

![Spectrogram with a value range from -120 dB to 0 dB](images/value-range-120-0db.jpg)
![Spectrogram with a value range from -80 dB to 0 dB](images/value-range-80-0db.jpg)
![Spectrogram with a value range from -80 dB to -50 dB](images/value-range-80-50db.jpg)

## Additional Analysis Methods

In addition to the Fourier transform, the SuperVP plugin offers other analyses to display the spectrogram of a sound:

* Cepstrum `{"identifier": "ircamsvp:supervpspectrogramcepstrum", "feature": "spectrogram"}`: a smoothed spectral envelope obtained from the cepstrum (the inverse Fourier transform of the log-magnitude spectrum), which separates the source and filter characteristics.
* LPC `{"identifier": "ircamsvp:supervpspectrogramlpc", "feature": "spectrogram"}`: a spectral envelope obtained by Linear Predictive Coding, which models the signal as a linear combination of past samples, commonly used for speech and formants.
* True Envelope `{"identifier": "ircamsvp:supervpspectrogramtrueenv", "feature": "spectrogram"}`: a spectral envelope obtained by iterative cepstral smoothing, which passes through the peaks of the partials without over-smoothing.
* Reassigned Spectrum `{"identifier": "ircamsvp:supervpspectrogramreaspectrum", "feature": "spectrogram"}`: a high-resolution time-frequency representation that sharpens the spectrogram by relocating the energy to the instantaneous frequency and time centers.

## Key Takeaways

* The window size controls the time/frequency precision trade-off.
* The overlapping increases the time sampling density and the smoothness of the display.
* The oversampling improves the display quality but not the actual frequency precision.
* The window type influences the spectral leakage and the width of the peaks.
* The graphical parameters improve the readability and the interpretation.
