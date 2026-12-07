use std::{
    error::Error,
    fs::File,
    io::{self, BufRead, Cursor, IsTerminal, Read, Write},
    path::{Path, PathBuf},
    time::Duration,
};

use ascii_chat::{
    Color, Options, Palette, RasterOptions, RenderContext, Renderer, RgbFrame, RgbaFrame,
};
use clap::{Parser, ValueEnum};
use image::{DynamicImage, ImageFormat, ImageReader, Limits, RgbImage, RgbaImage};

const ASCII_CAT_SOURCE_URL: &str = "https://cataas.com/cat";
const MAX_DOWNLOAD: usize = 16 * 1024 * 1024;

type Result<T> = std::result::Result<T, Box<dyn Error>>;

#[derive(Clone, Copy, Debug, PartialEq, Eq, ValueEnum)]
enum Encoding {
    Png,
    #[value(alias = "jpg")]
    Jpeg,
    Gif,
    Text,
}

impl Encoding {
    fn for_path(path: &Path, override_encoding: Option<Self>) -> Result<Self> {
        if let Some(encoding) = override_encoding {
            return Ok(encoding);
        }
        match path.extension() {
            None => Ok(Self::Png),
            Some(ext) if ext.is_empty() || ext.eq_ignore_ascii_case("png") => Ok(Self::Png),
            Some(ext) if ext.eq_ignore_ascii_case("jpg") || ext.eq_ignore_ascii_case("jpeg") => {
                Ok(Self::Jpeg)
            }
            Some(ext) if ext.eq_ignore_ascii_case("gif") => Ok(Self::Gif),
            Some(ext) if ext.eq_ignore_ascii_case("txt") => Ok(Self::Text),
            Some(ext) => Err(format!(
                "unsupported output extension {ext:?}. Select a format with --encoding"
            )
            .into()),
        }
    }

    fn image_format(self) -> Option<ImageFormat> {
        match self {
            Self::Png => Some(ImageFormat::Png),
            Self::Jpeg => Some(ImageFormat::Jpeg),
            Self::Gif => Some(ImageFormat::Gif),
            Self::Text => None,
        }
    }
}

#[derive(Clone, Copy, Debug, ValueEnum)]
enum TextRenderer {
    Luminance,
    Glyph,
}

#[derive(Debug, Parser)]
#[command(name = "ascii-cat", about = "Render a random Cataas cat as ASCII art")]
struct AsciiCatArgs {
    /// Write the ASCII art to a file. Use .txt for text.
    #[arg(long, value_name = "PATH")]
    output_file: Option<PathBuf>,

    /// Override the file format inferred from the extension. With no extension, defaults to PNG.
    #[arg(long, value_enum, ignore_case = true, requires = "output_file")]
    encoding: Option<Encoding>,

    #[arg(long, value_enum, default_value = "glyph")]
    renderer: TextRenderer,

    #[arg(long, default_value_t = 80)]
    columns: u32,

    #[arg(long, default_value_t = 24)]
    rows: u32,

    /// Use truecolor, with ANSI sequences in terminal and text file output.
    #[arg(long)]
    color: bool,

    /// Use a custom palette of single-cell glyphs.
    #[arg(long)]
    palette: Option<String>,
}

fn main() -> Result<()> {
    let args = AsciiCatArgs::parse();
    let stdin = io::stdin();
    let stdout = io::stdout();
    let stderr = io::stderr();
    let prompt = should_prompt_for_encoding(&stdin, &stdout);
    let confirmed = if prompt && !stderr.is_terminal() {
        confirm_encoding(&args, prompt, &mut stdin.lock(), &mut stdout.lock())?
    } else {
        confirm_encoding(&args, prompt, &mut stdin.lock(), &mut stderr.lock())?
    };
    if confirmed {
        run_ascii_cat(args, ASCII_CAT_SOURCE_URL, &mut stdout.lock())?;
    }
    Ok(())
}

fn should_prompt_for_encoding(stdin: &impl IsTerminal, stdout: &impl IsTerminal) -> bool {
    stdin.is_terminal() && stdout.is_terminal() && !automated_shell()
}

fn automated_shell() -> bool {
    [
        "CODEX_CI",
        "CODEX_THREAD_ID",
        "CLAUDECODE",
        "CURSOR_AGENT",
        "CI",
    ]
    .iter()
    .any(|name| {
        std::env::var_os(name)
            .is_some_and(|value| !value.is_empty() && value != "0" && value != "false")
    })
}

fn confirm_encoding(
    args: &AsciiCatArgs,
    prompt: bool,
    input: &mut impl BufRead,
    output: &mut impl Write,
) -> io::Result<bool> {
    let (Some(path), Some(encoding)) = (args.output_file.as_deref(), args.encoding) else {
        return Ok(true);
    };
    let Some(extension) = path.extension().filter(|extension| !extension.is_empty()) else {
        return Ok(true);
    };
    if Encoding::for_path(path, None).is_ok_and(|inferred| inferred == encoding) {
        return Ok(true);
    }
    let value = encoding
        .to_possible_value()
        .expect("all encodings have CLI values");
    writeln!(
        output,
        "Warning: --encoding {} overrides the file extension {extension:?}.",
        value.get_name(),
    )?;
    if !prompt {
        return Ok(true);
    }
    write!(output, "Continue? [y/N] ")?;
    output.flush()?;
    let mut response = String::new();
    input.read_line(&mut response)?;
    let response = response.trim();
    if response.eq_ignore_ascii_case("y") || response.eq_ignore_ascii_case("yes") {
        return Ok(true);
    }
    writeln!(output, "Cancelled.")?;
    Ok(false)
}

fn run_ascii_cat(args: AsciiCatArgs, url: &str, stdout: &mut impl Write) -> Result<()> {
    let destination = args
        .output_file
        .as_deref()
        .map(|path| Encoding::for_path(path, args.encoding).map(|encoding| (path, encoding)))
        .transpose()?;
    let options = Options {
        columns: args.columns,
        rows: args.rows,
        renderer: match args.renderer {
            TextRenderer::Luminance => Renderer::Luminance,
            TextRenderer::Glyph => Renderer::Glyph,
        },
        color: if args.color {
            Color::TrueColor
        } else {
            Color::None
        },
        palette: args.palette.map_or(Palette::Default, Palette::Custom),
        ..Options::default()
    };
    let mut renderer = RenderContext::new(options)?;

    let source_image = decode_source_image(&fetch_source_image(url)?)?;
    let frame = RgbFrame::new(
        source_image.as_raw(),
        source_image.width(),
        source_image.height(),
    )?;
    if let Some((path, encoding)) = destination {
        if let Some(format) = encoding.image_format() {
            let raster = renderer.render_rgba(frame, &RasterOptions::default())?;
            write_file(path, |file| write_image(file, format, raster))?;
        } else {
            let text = renderer.render(frame)?;
            write_file(path, |file| Ok(write_text(file, text)?))?;
        }
    } else {
        write_text(stdout, renderer.render(frame)?)?;
        stdout.flush()?;
    }
    Ok(())
}

fn fetch_source_image(url: &str) -> Result<Vec<u8>> {
    let config = ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(20)))
        .build();
    let agent = ureq::Agent::new_with_config(config);
    let mut response = agent.get(url).header("Accept", "image/*").call()?;
    read_body(response.body_mut().as_reader(), MAX_DOWNLOAD)
}

fn read_body(body: impl Read, limit: usize) -> Result<Vec<u8>> {
    let mut bytes = Vec::new();
    body.take(limit as u64 + 1).read_to_end(&mut bytes)?;
    if bytes.len() > limit {
        return Err("source image exceeds the download limit".into());
    }
    Ok(bytes)
}

fn decode_source_image(bytes: &[u8]) -> Result<RgbImage> {
    let mut reader = ImageReader::new(Cursor::new(bytes)).with_guessed_format()?;
    let mut limits = Limits::default();
    limits.max_image_width = Some(8192);
    limits.max_image_height = Some(8192);
    limits.max_alloc = Some(128 * 1024 * 1024);
    reader.limits(limits);
    let mut source_image = reader.decode()?;
    if source_image.width() > 3840 || source_image.height() > 2160 {
        source_image = source_image.thumbnail(3840, 2160);
    }
    if !source_image.color().has_alpha() {
        return Ok(source_image.into_rgb8());
    }

    // Composite transparent pixels over the black source viewport.
    let source_image = source_image.into_rgba8();
    Ok(RgbImage::from_fn(
        source_image.width(),
        source_image.height(),
        |x, y| {
            let [r, g, b, a] = source_image.get_pixel(x, y).0;
            image::Rgb(
                [r, g, b].map(|channel| ((u16::from(channel) * u16::from(a) + 127) / 255) as u8),
            )
        },
    ))
}

fn write_text(output: &mut impl Write, text: &str) -> io::Result<()> {
    output.write_all(text.as_bytes())?;
    output.write_all(b"\n")
}

fn write_image(file: &mut File, format: ImageFormat, raster: RgbaFrame<'_>) -> Result<()> {
    let row_bytes = raster.width as usize * 4;
    let mut pixels = Vec::with_capacity(row_bytes * raster.height as usize);
    for row in raster.pixels.chunks_exact(raster.stride) {
        pixels.extend_from_slice(&row[..row_bytes]);
    }
    let rgba = RgbaImage::from_raw(raster.width, raster.height, pixels)
        .ok_or("native raster dimensions do not match its pixels")?;
    let image = DynamicImage::ImageRgba8(rgba);

    if format == ImageFormat::Jpeg {
        DynamicImage::ImageRgb8(image.into_rgb8()).write_to(file, format)?;
    } else {
        image.write_to(file, format)?;
    }
    Ok(())
}

fn write_file(path: &Path, write: impl FnOnce(&mut File) -> Result<()>) -> Result<()> {
    let parent = path.parent().filter(|path| !path.as_os_str().is_empty());
    let mut file = tempfile::NamedTempFile::new_in(parent.unwrap_or_else(|| Path::new(".")))?;
    write(file.as_file_mut())?;
    file.flush()?;
    file.persist(path)?;
    Ok(())
}

#[cfg(test)]
mod tests;
