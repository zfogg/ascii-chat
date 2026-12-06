//! Typed values for configuration, CLI arguments, and session settings.

use std::{
    ffi::{CStr, c_char},
    fmt,
    str::FromStr,
};

use crate::{Backend, Color, Filter, Fit, Mode, Palette, Renderer, Theme};

/// A string did not match a known option value.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ParseOptionError {
    kind: &'static str,
    value: String,
}

impl fmt::Display for ParseOptionError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(formatter, "unknown {} value {:?}", self.kind, self.value)
    }
}

impl std::error::Error for ParseOptionError {}

macro_rules! string_values {
    ($kind:ident { $($variant:ident => $canonical:literal $(| $alias:literal)*),+ $(,)? }) => {
        impl $kind {
            /// Canonical spelling for this option value.
            pub const fn as_str(self) -> &'static str {
                match self {
                    $(Self::$variant => $canonical),+
                }
            }
        }

        impl fmt::Display for $kind {
            fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
                formatter.write_str(self.as_str())
            }
        }

        impl FromStr for $kind {
            type Err = ParseOptionError;

            fn from_str(value: &str) -> Result<Self, Self::Err> {
                $(
                    if value.eq_ignore_ascii_case($canonical)
                        $(|| value.eq_ignore_ascii_case($alias))*
                    {
                        return Ok(Self::$variant);
                    }
                )+
                Err(ParseOptionError { kind: stringify!($kind), value: value.into() })
            }
        }
    }
}

string_values!(Renderer { Luminance => "luminance", Glyph => "glyph" });
string_values!(Color {
    Auto => "auto",
    None => "none" | "mono",
    Ansi16 => "16",
    Ansi256 => "256",
    TrueColor => "truecolor",
});
string_values!(Mode {
    Foreground => "foreground" | "fg",
    Background => "background" | "bg",
    HalfBlock => "half-block",
});
string_values!(Filter {
    None => "none", Black => "black", White => "white", Green => "green",
    Magenta => "magenta", Fuchsia => "fuchsia", Orange => "orange", Teal => "teal",
    Cyan => "cyan", Pink => "pink", Red => "red", Yellow => "yellow",
    Rainbow => "rainbow",
});
string_values!(Theme { Dark => "dark", Light => "light", Auto => "auto" });
string_values!(Fit { Stretch => "stretch", Contain => "contain", Cover => "cover" });
string_values!(Backend { Auto => "auto", Scalar => "scalar" });

/// Named character palettes supplied by the native renderer.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(i32)]
pub enum PalettePreset {
    #[default]
    Standard = 1,
    Blocks = 2,
    Digital = 3,
    Minimal = 4,
    Cool = 5,
    Braille = 7,
}

string_values!(PalettePreset {
    Standard => "standard", Blocks => "blocks", Digital => "digital",
    Minimal => "minimal", Cool => "cool", Braille => "braille",
});

unsafe extern "C" {
    fn asciichat_rust_v1_palette_chars(preset: i32, glyph: bool) -> *const c_char;
}

impl PalettePreset {
    /// Characters used by the selected renderer for this built-in palette.
    pub fn characters(self, renderer: Renderer) -> &'static str {
        // Built-in palette and glyph atlas strings are static UTF-8 storage.
        let characters =
            unsafe { asciichat_rust_v1_palette_chars(self as i32, renderer == Renderer::Glyph) };
        assert!(!characters.is_null(), "native palette preset is missing");
        unsafe { CStr::from_ptr(characters) }
            .to_str()
            .expect("native palette is UTF-8")
    }
}

impl From<PalettePreset> for Palette {
    fn from(preset: PalettePreset) -> Self {
        match preset {
            PalettePreset::Standard => Self::Standard,
            PalettePreset::Blocks => Self::Blocks,
            PalettePreset::Digital => Self::Digital,
            PalettePreset::Minimal => Self::Minimal,
            PalettePreset::Cool => Self::Cool,
            PalettePreset::Braille => Self::Braille,
        }
    }
}

impl Palette {
    /// Palette option name. The characters of a custom palette are supplied
    /// separately, for example as the value of `--palette-chars`.
    pub const fn kind_name(&self) -> &'static str {
        match self {
            Self::Default => "default",
            Self::Standard => PalettePreset::Standard.as_str(),
            Self::Blocks => PalettePreset::Blocks.as_str(),
            Self::Digital => PalettePreset::Digital.as_str(),
            Self::Minimal => PalettePreset::Minimal.as_str(),
            Self::Cool => PalettePreset::Cool.as_str(),
            Self::Braille => PalettePreset::Braille.as_str(),
            Self::Custom(_) => "custom",
        }
    }
}

macro_rules! named_option {
    ($(#[$documentation:meta])* $kind:ident { $($variant:ident => $name:literal),+ $(,)? }) => {
        $(#[$documentation])*
        #[derive(Clone, Copy, Debug, Eq, PartialEq)]
        pub enum $kind {
            $($variant),+
        }

        string_values!($kind { $($variant => $name),+ });
    };
}

named_option!(/// Automatic selection, forced enablement, or forced disablement.
    TerminalSetting { Auto => "auto", Enabled => "true", Disabled => "false" });
named_option!(/// Source used by audio visualizations.
    AudioSource { All => "all", Call => "call", Microphone => "mic", Media => "media" });
named_option!(/// Audio inputs used during capture.
AudioCaptureSource {
    Auto => "auto", Microphone => "mic", Media => "media", Both => "both",
    Remote => "remote",
});
named_option!(/// Transport for the MCP server.
    McpTransport { Http => "http", Stdio => "stdio" });
named_option!(/// Minimum diagnostic severity.
LogLevel {
    Dev => "dev", Debug => "debug", Info => "info", Warn => "warn",
    Error => "error", Fatal => "fatal",
});
named_option!(/// Shell for completion generation.
CompletionShell {
    Bash => "bash", Fish => "fish", Zsh => "zsh", PowerShell => "powershell",
});
named_option!(/// Whether a session attempts to reconnect automatically.
    Reconnect { Off => "off", Auto => "auto" });
named_option!(/// Native synthetic video source and its registry spelling.
    Pattern { Standard => "0", Animated => "1" });

/// Video upload encoder selection.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum VideoEncoder {
    #[default]
    Auto,
    Raw,
    H264,
    H265,
}

string_values!(VideoEncoder {
    Auto => "auto", Raw => "raw", H264 => "h264", H265 => "hevc" | "h265",
});

impl Pattern {
    pub(crate) const fn native_index(self) -> i32 {
        match self {
            Self::Standard => 0,
            Self::Animated => 1,
        }
    }
}

unsafe extern "C" {
    fn options_apply_json(json: *const u8, len: usize, remote_only: bool) -> i32;
    fn asciichat_rust_v1_options_values() -> *mut c_char;
    fn asciichat_rust_v1_text_free(text: *mut c_char);
}

/// Apply a native options JSON patch atomically to the shared SDK runtime.
/// Individual [crate::RenderContext] values use their own [crate::Options].
pub fn apply_json(patch: &str) -> Result<(), crate::Error> {
    crate::discovery::initialize_native()?;
    crate::check("options patch", unsafe {
        options_apply_json(patch.as_ptr(), patch.len(), false)
    })
}

/// Serialize the SDK's live option registry values in native JSON format.
pub fn values_json() -> Result<String, crate::Error> {
    crate::discovery::initialize_native()?;
    let values = unsafe { asciichat_rust_v1_options_values() };
    if values.is_null() {
        return Err(crate::Error::InvalidOptions);
    }
    let result = unsafe { CStr::from_ptr(values) }
        .to_str()
        .map(str::to_owned);
    unsafe { asciichat_rust_v1_text_free(values) };
    result.map_err(crate::Error::InvalidText)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renderer_options_use_registry_spellings() {
        assert_eq!(Renderer::Glyph.to_string(), "glyph");
        assert_eq!("MoNo".parse::<Color>().unwrap(), Color::None);
        assert_eq!("fg".parse::<Mode>().unwrap().as_str(), "foreground");
        assert_eq!("bg".parse::<Mode>().unwrap(), Mode::Background);
        assert_eq!("rainbow".parse::<Filter>().unwrap(), Filter::Rainbow);
        assert_eq!("light".parse::<Theme>().unwrap(), Theme::Light);
        assert_eq!(Palette::from(PalettePreset::Braille), Palette::Braille);
        assert_eq!(Palette::Custom(" @".into()).kind_name(), "custom");
        assert!("invalid".parse::<PalettePreset>().is_err());
    }

    #[test]
    fn other_registry_enums_round_trip() {
        assert_eq!(AudioSource::Call.as_str().parse(), Ok(AudioSource::Call));
        assert_eq!(AudioCaptureSource::Remote.to_string(), "remote");
        assert_eq!("stdio".parse(), Ok(McpTransport::Stdio));
        assert_eq!(LogLevel::Warn.as_str().parse(), Ok(LogLevel::Warn));
        assert_eq!("powershell".parse(), Ok(CompletionShell::PowerShell));
        assert_eq!("off".parse(), Ok(Reconnect::Off));
        assert_eq!("1".parse(), Ok(Pattern::Animated));
        assert_eq!("cover".parse(), Ok(Fit::Cover));
        assert_eq!("scalar".parse(), Ok(Backend::Scalar));
    }

    #[test]
    fn native_palette_characters_are_available() {
        let standard = PalettePreset::Standard.characters(Renderer::Luminance);
        assert!(standard.is_ascii() && standard.starts_with(' ') && standard.contains('M'));
        let braille = PalettePreset::Braille.characters(Renderer::Glyph);
        assert!(
            braille
                .chars()
                .any(|c| ('\u{2800}'..='\u{28ff}').contains(&c))
        );
    }

    #[test]
    fn registry_reports_values_and_rejects_malformed_patches() {
        assert!(values_json().unwrap().contains("renderer"));
        assert!(apply_json("{").is_err());
    }
}
