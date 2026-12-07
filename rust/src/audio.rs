//! Stateful Opus audio encoding and decoding.

use std::{
    ffi::{CStr, c_char},
    ptr::{self, NonNull},
};

use crate::{Error, check};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum OpusApplication {
    Voice = 2048,
    Music = 2049,
    LowDelay = 2051,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum Channels {
    Mono = 1,
    Stereo = 2,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum SampleRate {
    Hz8000 = 8_000,
    Hz12000 = 12_000,
    Hz16000 = 16_000,
    Hz24000 = 24_000,
    Hz48000 = 48_000,
}

enum NativeCodec {}
enum NativeProcessor {}

unsafe extern "C" {
    fn audio_visualization_submit(source: i32, pcm: *const f32, count: usize);
    fn audio_visualization_submit_stereo(source: i32, pcm: *const f32, count: usize);
    fn audio_visualization_fft_init() -> i32;
    fn audio_visualization_render_fft(
        width: u32,
        height: u32,
        source: i32,
        color: bool,
        shade: i32,
        flip_x: bool,
        flip_y: bool,
    ) -> *mut c_char;
    fn audio_visualization_render_waveform(
        width: u32,
        height: u32,
        source: i32,
        color: bool,
        shade: i32,
        flip_x: bool,
        flip_y: bool,
    ) -> *mut c_char;
    fn asciichat_rust_v1_text_free(text: *mut c_char);
    fn asciichat_rust_v1_audio_processor_new(
        sample_rate: i32,
        channels: i32,
        bypass: bool,
        out: &mut *mut NativeProcessor,
    ) -> i32;
    fn audio_processor_process(
        processor: *mut NativeProcessor,
        input: *const f32,
        output: *mut f32,
        count: usize,
    ) -> i32;
    fn audio_processor_reset(processor: *mut NativeProcessor) -> i32;
    fn audio_processor_destroy(processor: *mut NativeProcessor);
    fn opus_codec_create_encoder_channels(
        application: i32,
        sample_rate: i32,
        bitrate: i32,
        channels: i32,
    ) -> *mut NativeCodec;
    fn opus_codec_create_decoder_channels(sample_rate: i32, channels: i32) -> *mut NativeCodec;
    fn opus_codec_encode(
        codec: *mut NativeCodec,
        samples: *const f32,
        count: i32,
        output: *mut u8,
        capacity: usize,
    ) -> usize;
    fn opus_codec_decode(
        codec: *mut NativeCodec,
        packet: *const u8,
        length: usize,
        output: *mut f32,
        capacity: i32,
    ) -> i32;
    fn opus_codec_set_bitrate(codec: *mut NativeCodec, bitrate: i32) -> i32;
    fn opus_codec_get_bitrate(codec: *mut NativeCodec) -> i32;
    fn opus_codec_set_dtx(codec: *mut NativeCodec, enabled: i32) -> i32;
    fn opus_codec_destroy(codec: *mut NativeCodec);
}

/// Input feed in the SDK's shared visualization history.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum VisualizationSource {
    Microphone = 0,
    Media = 1,
    Remote = 2,
    LocalMix = 3,
    Mix = 4,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Visualization {
    Waveform,
    Spectrum,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum VisualizationColor {
    Monochrome = -1,
    #[default]
    Standard = 0,
    Darker = 1,
    Brighter = 2,
}

/// Submit 48 kHz PCM to the application-wide visualization history.
pub fn submit_visualization_samples(
    source: VisualizationSource,
    channels: Channels,
    samples: &[f32],
) -> Result<(), Error> {
    if matches!(
        source,
        VisualizationSource::LocalMix | VisualizationSource::Mix
    ) {
        return Err(Error::InvalidAudio);
    }
    if !samples.is_empty() {
        interleaved_count(samples.len(), channels)?;
        let submit = match channels {
            Channels::Mono => audio_visualization_submit,
            Channels::Stereo => audio_visualization_submit_stereo,
        };
        unsafe { submit(source as i32, samples.as_ptr(), samples.len()) };
    }
    Ok(())
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct VisualizationOptions {
    pub columns: u16,
    pub rows: u16,
    pub source: VisualizationSource,
    pub color: VisualizationColor,
    pub flip_x: bool,
    pub flip_y: bool,
}

/// Render a waveform or frequency spectrum as terminal text.
pub fn render_visualization(
    kind: Visualization,
    options: VisualizationOptions,
) -> Result<String, Error> {
    if options.columns == 0 || options.rows == 0 {
        return Err(Error::InvalidAudio);
    }
    let render = match kind {
        Visualization::Waveform => audio_visualization_render_waveform,
        Visualization::Spectrum => {
            check("audio spectrum initialization", unsafe {
                audio_visualization_fft_init()
            })?;
            audio_visualization_render_fft
        }
    };
    let text = unsafe {
        render(
            u32::from(options.columns),
            u32::from(options.rows),
            options.source as i32,
            options.color != VisualizationColor::Monochrome,
            (options.color as i32).max(0),
            options.flip_x,
            options.flip_y,
        )
    };
    let text = NonNull::new(text).ok_or(Error::InvalidAudio)?;
    // This allocation belongs to the SDK and is copied before freeing it.
    let result = unsafe { CStr::from_ptr(text.as_ptr()) }
        .to_str()
        .map(str::to_owned);
    unsafe { asciichat_rust_v1_text_free(text.as_ptr()) };
    result.map_err(Error::InvalidText)
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum Processing {
    #[default]
    Microphone,
    Bypass,
}

/// Native audio conditioning with reusable state for one PCM stream.
pub struct AudioProcessor {
    handle: NonNull<NativeProcessor>,
    channels: Channels,
}

impl AudioProcessor {
    pub fn new(
        rate: SampleRate,
        channels: Channels,
        processing: Processing,
    ) -> Result<Self, Error> {
        let mut out = ptr::null_mut();
        check("audio processor creation", unsafe {
            asciichat_rust_v1_audio_processor_new(
                rate as i32,
                channels as i32,
                processing == Processing::Bypass,
                &mut out,
            )
        })?;
        Ok(Self {
            handle: NonNull::new(out).expect("successful processor creation returns a handle"),
            channels,
        })
    }

    pub fn process(&mut self, input: &[f32], output: &mut [f32]) -> Result<(), Error> {
        if output.len() != input.len() {
            return Err(Error::InvalidAudio);
        }
        interleaved_count(input.len(), self.channels)?;
        check("audio processing", unsafe {
            audio_processor_process(
                self.handle.as_ptr(),
                input.as_ptr(),
                output.as_mut_ptr(),
                input.len(),
            )
        })
    }

    pub fn process_in_place(&mut self, samples: &mut [f32]) -> Result<(), Error> {
        interleaved_count(samples.len(), self.channels)?;
        let data = samples.as_mut_ptr();
        // The native audio processor explicitly permits in-place aliasing.
        check("audio processing", unsafe {
            audio_processor_process(self.handle.as_ptr(), data, data, samples.len())
        })
    }

    pub fn reset(&mut self) -> Result<(), Error> {
        check("audio processor reset", unsafe {
            audio_processor_reset(self.handle.as_ptr())
        })
    }
}

impl Drop for AudioProcessor {
    fn drop(&mut self) {
        unsafe { audio_processor_destroy(self.handle.as_ptr()) };
    }
}

/// The mixed stereo samples and single-frame ACIP Opus batch for one capture.
#[derive(Debug)]
pub struct CapturedAudio<'a> {
    pub stereo_samples: &'a [f32],
    pub opus_batch: &'a [u8],
}

/// Conditions microphone PCM, mixes stereo media, and encodes a 20 ms capture.
pub struct AudioCapture {
    processor: AudioProcessor,
    encoder: OpusEncoder,
    mixed: Vec<f32>,
    mono: Vec<f32>,
    payload: [u8; 4018],
}

impl AudioCapture {
    pub fn new(
        rate: SampleRate,
        channels: Channels,
        processing: Processing,
        application: OpusApplication,
        bitrate: u32,
    ) -> Result<Self, Error> {
        let frame_samples = rate as usize / 50;
        let mut payload = [0; 4018];
        payload[..4].copy_from_slice(&(rate as u32).to_be_bytes());
        payload[4..8].copy_from_slice(&20u32.to_be_bytes());
        payload[8..12].copy_from_slice(&1u32.to_be_bytes());
        Ok(Self {
            processor: AudioProcessor::new(rate, Channels::Stereo, processing)?,
            encoder: OpusEncoder::new(application, rate, channels, bitrate)?,
            mixed: vec![0.0; 2 * frame_samples],
            mono: if channels == Channels::Mono {
                vec![0.0; frame_samples]
            } else {
                Vec::new()
            },
            payload,
        })
    }

    pub fn stereo_samples_per_frame(&self) -> usize {
        self.mixed.len()
    }

    /// Accept two stereo input frames. Pass silence for an unavailable source.
    pub fn process(
        &mut self,
        microphone: &[f32],
        media: &[f32],
    ) -> Result<CapturedAudio<'_>, Error> {
        if media.len() != self.mixed.len() {
            return Err(Error::InvalidAudio);
        }
        self.processor.process(microphone, &mut self.mixed)?;
        for (mixed, media) in self.mixed.iter_mut().zip(media) {
            *mixed = (*mixed + media).clamp(-1.0, 1.0);
        }
        let samples = match self.encoder.channels {
            Channels::Stereo => &self.mixed,
            Channels::Mono => {
                let (stereo, _) = self.mixed.as_chunks::<2>();
                for (mono, pair) in self.mono.iter_mut().zip(stereo) {
                    *mono = (pair[0] + pair[1]) * 0.5;
                }
                &self.mono
            }
        };
        let encoded = self.encoder.encode(samples, &mut self.payload[18..])?.len();
        self.payload[16..18].copy_from_slice(&(encoded as u16).to_be_bytes());
        Ok(CapturedAudio {
            stereo_samples: &self.mixed,
            opus_batch: &self.payload[..18 + encoded],
        })
    }
}

struct Codec(NonNull<NativeCodec>);

impl Drop for Codec {
    fn drop(&mut self) {
        unsafe { opus_codec_destroy(self.0.as_ptr()) };
    }
}

/// Opus encoder for PCM with samples interleaved by channel.
pub struct OpusEncoder {
    codec: Codec,
    channels: Channels,
}

impl OpusEncoder {
    pub fn new(
        application: OpusApplication,
        rate: SampleRate,
        channels: Channels,
        bitrate: u32,
    ) -> Result<Self, Error> {
        let bitrate = i32::try_from(bitrate).map_err(|_| Error::InvalidAudio)?;
        let codec = unsafe {
            opus_codec_create_encoder_channels(
                application as i32,
                rate as i32,
                bitrate,
                channels as i32,
            )
        };
        Ok(Self {
            codec: Codec(NonNull::new(codec).ok_or(Error::InvalidAudio)?),
            channels,
        })
    }

    /// Encode one PCM frame into caller-owned packet storage.
    pub fn encode<'a>(&mut self, samples: &[f32], packet: &'a mut [u8]) -> Result<&'a [u8], Error> {
        let count = interleaved_count(samples.len(), self.channels)?;
        if packet.is_empty() || packet.len() > i32::MAX as usize {
            return Err(Error::InvalidAudio);
        }
        let written = unsafe {
            opus_codec_encode(
                self.codec.0.as_ptr(),
                samples.as_ptr(),
                count,
                packet.as_mut_ptr(),
                packet.len(),
            )
        };
        if written == 0 {
            return Err(Error::InvalidAudio);
        }
        packet.get(..written).ok_or(Error::InvalidAudio)
    }

    pub fn set_bitrate(&mut self, bitrate: u32) -> Result<(), Error> {
        let bitrate = i32::try_from(bitrate).map_err(|_| Error::InvalidAudio)?;
        check("Opus bitrate", unsafe {
            opus_codec_set_bitrate(self.codec.0.as_ptr(), bitrate)
        })
    }

    pub fn bitrate(&self) -> Result<u32, Error> {
        let rate = unsafe { opus_codec_get_bitrate(self.codec.0.as_ptr()) };
        u32::try_from(rate).map_err(|_| Error::InvalidAudio)
    }

    pub fn set_dtx(&mut self, enabled: bool) -> Result<(), Error> {
        check("Opus DTX", unsafe {
            opus_codec_set_dtx(self.codec.0.as_ptr(), i32::from(enabled))
        })
    }
}

/// Opus decoder that writes interleaved PCM into caller-owned storage.
pub struct OpusDecoder {
    codec: Codec,
    channels: Channels,
}

impl OpusDecoder {
    pub fn new(rate: SampleRate, channels: Channels) -> Result<Self, Error> {
        let codec = unsafe { opus_codec_create_decoder_channels(rate as i32, channels as i32) };
        Ok(Self {
            codec: Codec(NonNull::new(codec).ok_or(Error::InvalidAudio)?),
            channels,
        })
    }

    /// Pass an empty packet to conceal a lost frame. For concealment the PCM
    /// buffer length sets the requested frame duration.
    pub fn decode<'a>(
        &mut self,
        packet: &[u8],
        samples: &'a mut [f32],
    ) -> Result<&'a [f32], Error> {
        let capacity = interleaved_count(samples.len(), self.channels)?;
        if packet.len() > i32::MAX as usize {
            return Err(Error::InvalidAudio);
        }
        let packet_data = if packet.is_empty() {
            ptr::null()
        } else {
            packet.as_ptr()
        };
        let count = unsafe {
            opus_codec_decode(
                self.codec.0.as_ptr(),
                packet_data,
                packet.len(),
                samples.as_mut_ptr(),
                capacity,
            )
        };
        let count = usize::try_from(count).map_err(|_| Error::InvalidAudio)?;
        samples.get(..count).ok_or(Error::InvalidAudio)
    }
}

fn interleaved_count(length: usize, channels: Channels) -> Result<i32, Error> {
    if length == 0 || !length.is_multiple_of(channels as usize) {
        return Err(Error::InvalidAudio);
    }
    i32::try_from(length).map_err(|_| Error::InvalidAudio)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn visualization_accepts_pcm_and_renders_text() {
        let samples: Vec<_> = (0..512).map(|n| (n as f32 * 0.1).sin()).collect();
        submit_visualization_samples(VisualizationSource::Media, Channels::Mono, &samples).unwrap();
        let options = VisualizationOptions {
            columns: 40,
            rows: 8,
            source: VisualizationSource::Media,
            color: VisualizationColor::Monochrome,
            flip_x: false,
            flip_y: false,
        };
        for kind in [Visualization::Waveform, Visualization::Spectrum] {
            let text = render_visualization(kind, options).unwrap();
            assert!(!text.is_empty());
        }
    }

    #[test]
    fn capture_mixes_and_serializes_one_opus_batch() {
        let mut capture = AudioCapture::new(
            SampleRate::Hz48000,
            Channels::Mono,
            Processing::Bypass,
            OpusApplication::Voice,
            32_000,
        )
        .unwrap();
        let count = capture.stereo_samples_per_frame();
        let mic = vec![0.25; count];
        let media = vec![0.5; count];
        assert!(capture.process(&mic, &media[..count - 1]).is_err());
        let captured = capture.process(&mic, &media).unwrap();
        assert!(captured.stereo_samples.iter().all(|sample| *sample == 0.75));
        let packet = captured.opus_batch;
        assert_eq!(&packet[..4], &48_000u32.to_be_bytes());
        assert_eq!(
            usize::from(u16::from_be_bytes(packet[16..18].try_into().unwrap())),
            packet.len() - 18
        );
        let mut decoder = OpusDecoder::new(SampleRate::Hz48000, Channels::Mono).unwrap();
        let mut pcm = [0.0; 960];
        assert_eq!(decoder.decode(&packet[18..], &mut pcm).unwrap().len(), 960);
    }

    #[test]
    fn encode_and_decode_pcm_at_runtime_bitrate() {
        let mut encoder = OpusEncoder::new(
            OpusApplication::Voice,
            SampleRate::Hz48000,
            Channels::Stereo,
            32_000,
        )
        .unwrap();
        let mut decoder = OpusDecoder::new(SampleRate::Hz48000, Channels::Stereo).unwrap();
        encoder.set_bitrate(64_000).unwrap();
        assert_eq!(encoder.bitrate().unwrap(), 64_000);
        encoder.set_dtx(false).unwrap();
        let mut packet = [0; 1500];
        let input = [0.25; 1920];
        assert!(encoder.encode(&input[..1919], &mut packet).is_err());
        let packet = encoder.encode(&input, &mut packet).unwrap();
        let mut pcm = [0.0; 1920];
        let decoded = decoder.decode(packet, &mut pcm).unwrap();
        assert_eq!(decoded.len(), input.len());
        assert!(decoded.iter().any(|sample| sample.abs() > 0.001));
        assert_eq!(decoder.decode(&[], &mut pcm).unwrap().len(), input.len());
    }
}
