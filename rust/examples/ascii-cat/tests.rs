use super::*;
use std::{net::TcpListener, thread};

const PNG: &[u8] = b"\x89PNG\r\n\x1a\n";
const JPEG: &[u8] = b"\xff\xd8\xff";
const GIF: &[u8] = b"GIF89a";

fn args(arguments: &[&str]) -> AsciiCatArgs {
    AsciiCatArgs::try_parse_from(std::iter::once("ascii-cat").chain(arguments.iter().copied()))
        .unwrap()
}

fn fixture(format: ImageFormat) -> Vec<u8> {
    let pixels = RgbImage::from_fn(16, 8, |x, _| {
        let value = if x < 8 { 0 } else { 255 };
        image::Rgb([value; 3])
    });
    let mut output = Cursor::new(Vec::new());
    DynamicImage::ImageRgb8(pixels)
        .write_to(&mut output, format)
        .unwrap();
    output.into_inner()
}

fn serve(
    status: &'static str,
    headers: impl Into<String>,
    bytes: Vec<u8>,
) -> (String, thread::JoinHandle<String>) {
    let listener = TcpListener::bind(("127.0.0.1", 0)).unwrap();
    let url = format!("http://{}/cat", listener.local_addr().unwrap());
    let headers = headers.into();
    let server = thread::spawn(move || {
        let (mut socket, _) = listener.accept().unwrap();
        socket
            .set_read_timeout(Some(Duration::from_secs(5)))
            .unwrap();
        let mut request = Vec::new();
        while !request.ends_with(b"\r\n\r\n") {
            let mut byte = [0];
            socket.read_exact(&mut byte).unwrap();
            request.push(byte[0]);
        }
        if headers.is_empty() {
            write!(
                socket,
                "HTTP/1.1 {status}\r\nConnection: close\r\nContent-Length: {}\r\n\r\n",
                bytes.len()
            )
            .unwrap();
        } else {
            write!(
                socket,
                "HTTP/1.1 {status}\r\nConnection: close\r\n{headers}\r\n"
            )
            .unwrap();
        }
        socket.write_all(&bytes).unwrap();
        String::from_utf8(request).unwrap()
    });
    (url, server)
}

#[test]
fn cli_defaults_to_glyph_stdout() {
    let args = args(&[]);
    assert!(matches!(args.renderer, TextRenderer::Glyph));
    assert_eq!((args.columns, args.rows), (80, 24));
    assert!(!args.color);
    assert!(args.palette.is_none());
    assert!(args.output_file.is_none());
    assert!(args.encoding.is_none());
}

#[test]
fn cli_accepts_both_jpeg_spellings_and_mixed_case() {
    for name in ["jpg", "jpeg", "JPG", "JpEg"] {
        assert_eq!(
            args(&["--output-file", "ascii-cat", "--encoding", name]).encoding,
            Some(Encoding::Jpeg),
        );
    }
}

#[test]
fn cli_rejects_invalid_arguments() {
    for arguments in [
        vec!["--encoding", "png"],
        vec!["--encoding", "text"],
        vec!["--output-file"],
        vec!["--output-file", "ascii-cat", "--encoding", "webp"],
        vec!["--renderer", "missing"],
        vec!["--columns", "-1"],
        vec!["--rows", "abc"],
        vec!["--columns", "4294967296"],
    ] {
        assert!(
            AsciiCatArgs::try_parse_from(std::iter::once("ascii-cat").chain(arguments.clone()))
                .is_err(),
            "{arguments:?}",
        );
    }
}

#[test]
fn encoding_uses_the_final_extension_or_defaults_to_png() {
    for (path, expected) in [
        ("ascii-cat", Encoding::Png),
        (".ascii-cat", Encoding::Png),
        ("ascii-cat.", Encoding::Png),
        ("ascii-cat.png", Encoding::Png),
        ("ascii-cat.JPG", Encoding::Jpeg),
        ("ascii-cat.JpEg", Encoding::Jpeg),
        ("ascii-cat.GIF", Encoding::Gif),
        ("ascii-cat.TxT", Encoding::Text),
        ("ascii-cat.png.txt", Encoding::Text),
        ("photos.v1/ascii-cat", Encoding::Png),
        ("ascii-cat.png.gif", Encoding::Gif),
        ("ascii-cat photo.PnG", Encoding::Png),
    ] {
        assert_eq!(Encoding::for_path(Path::new(path), None).unwrap(), expected);
    }
}

#[test]
fn explicit_encoding_overrides_supported_and_unknown_extensions() {
    for path in [
        "ascii-cat",
        "ascii-cat.png",
        "ascii-cat.JPG",
        "ascii-cat.gif",
        "ascii-cat.txt",
        "ascii-cat.webp",
    ] {
        for encoding in [Encoding::Png, Encoding::Jpeg, Encoding::Gif, Encoding::Text] {
            assert_eq!(
                Encoding::for_path(Path::new(path), Some(encoding)).unwrap(),
                encoding,
            );
        }
    }
    for path in ["ascii-cat.webp", "ascii-cat.png.backup"] {
        assert!(Encoding::for_path(Path::new(path), None).is_err());
    }
}

#[test]
fn matching_encodings_and_extensionless_paths_are_quiet() {
    for (name, encoding) in [
        ("output.JPG", "jpeg"),
        ("output.JPEG", "jpg"),
        ("output.TxT", "text"),
        ("output", "gif"),
    ] {
        let args = args(&["--output-file", name, "--encoding", encoding]);
        let mut input = Cursor::new(b"n\n");
        let mut stderr = Vec::new();
        assert!(confirm_encoding(&args, true, &mut input, &mut stderr).unwrap());
        assert_eq!(input.position(), 0);
        assert!(stderr.is_empty());
    }
}

#[test]
fn mismatched_encodings_warn_without_reading_noninteractive_input() {
    for name in ["output.txt", "output.unknown"] {
        let args = args(&["--output-file", name, "--encoding", "png"]);
        let mut input = Cursor::new(b"n\n");
        let mut stderr = Vec::new();
        assert!(confirm_encoding(&args, false, &mut input, &mut stderr).unwrap());
        assert_eq!(input.position(), 0);
        let warning = String::from_utf8(stderr).unwrap();
        assert!(warning.starts_with("Warning: --encoding png"));
        assert!(!warning.contains("[y/N]"));
    }
}

#[test]
fn interactive_mismatch_requires_an_explicit_yes() {
    let args = args(&["--output-file", "output.png", "--encoding", "text"]);
    for (response, expected) in [
        ("y\n", true),
        (" YES \n", true),
        ("\n", false),
        ("", false),
        ("n\n", false),
        ("maybe\n", false),
    ] {
        let mut stderr = Vec::new();
        assert_eq!(
            confirm_encoding(&args, true, &mut Cursor::new(response), &mut stderr).unwrap(),
            expected,
        );
        let warning = String::from_utf8(stderr).unwrap();
        assert!(warning.starts_with("Warning: --encoding text"));
        assert!(warning.contains("Continue? [y/N]"));
        assert_eq!(warning.contains("Cancelled."), !expected);
    }
}

#[test]
fn download_limit_accepts_exact_boundary_and_rejects_overflow() {
    assert_eq!(read_body(&b"abc"[..], 3).unwrap(), b"abc");
    assert!(read_body(&b"abcd"[..], 3).is_err());
    assert!(read_body(&b""[..], 3).unwrap().is_empty());
}

#[test]
fn fetch_follows_redirect_and_reads_chunked_image() {
    let png = fixture(ImageFormat::Png);
    let mut chunks = format!("{:x}\r\n", png.len()).into_bytes();
    chunks.extend_from_slice(&png);
    chunks.extend_from_slice(b"\r\n0\r\n\r\n");
    let (target, target_server) = serve("200 OK", "Transfer-Encoding: chunked\r\n", chunks);
    let (url, redirect_server) = serve(
        "302 Found",
        format!("Location: {target}\r\nContent-Length: 0\r\n"),
        Vec::new(),
    );
    assert_eq!(fetch_source_image(&url).unwrap(), png);
    redirect_server.join().unwrap();
    target_server.join().unwrap();
}

#[test]
fn decoder_sniffs_png_jpeg_and_gif() {
    for format in [ImageFormat::Png, ImageFormat::Jpeg, ImageFormat::Gif] {
        let decoded = decode_source_image(&fixture(format)).unwrap();
        assert_eq!(decoded.dimensions(), (16, 8));
        assert!(decoded.get_pixel(0, 0).0[0] < 20);
        assert!(decoded.get_pixel(15, 7).0[0] > 235);
    }
}

#[test]
fn decoder_rejects_empty_invalid_and_truncated_images() {
    for bytes in [
        &[][..],
        b"<html>oops</html>",
        PNG,
        JPEG,
        GIF,
        &fixture(ImageFormat::Png)[..40],
    ] {
        assert!(decode_source_image(bytes).is_err(), "{bytes:?}");
    }
}

#[test]
fn decoder_composites_transparency_and_resizes_oversized_images() {
    let alpha = RgbaImage::from_raw(2, 1, vec![255, 200, 100, 0, 255, 128, 64, 128]).unwrap();
    let mut file = Cursor::new(Vec::new());
    DynamicImage::ImageRgba8(alpha)
        .write_to(&mut file, ImageFormat::Png)
        .unwrap();
    assert_eq!(
        decode_source_image(file.get_ref()).unwrap().into_raw(),
        [0, 0, 0, 128, 64, 32]
    );

    for (width, height, expected) in [(3844, 4, Some((3840, 4))), (2, 8193, None)] {
        let mut file = Cursor::new(Vec::new());
        DynamicImage::ImageRgb8(RgbImage::new(width, height))
            .write_to(&mut file, ImageFormat::Png)
            .unwrap();
        assert_eq!(
            decode_source_image(file.get_ref())
                .ok()
                .map(|img| img.dimensions()),
            expected
        );
    }
}

#[test]
fn terminal_output_is_grid_shaped_for_both_renderers() {
    for kind in ["luminance", "glyph"] {
        let (url, server) = serve("200 OK", "", fixture(ImageFormat::Png));
        let mut stdout = Vec::new();
        run_ascii_cat(
            args(&[
                "--columns",
                "4",
                "--rows",
                "2",
                "--renderer",
                kind,
                "--palette",
                " @",
            ]),
            &url,
            &mut stdout,
        )
        .unwrap();
        let output = std::str::from_utf8(&stdout).unwrap();
        assert_eq!(output.lines().map(str::len).collect::<Vec<_>>(), [4, 4]);
        assert!(output.contains('@'));
        let request = server.join().unwrap().to_ascii_lowercase();
        assert!(request.starts_with("get /cat http/1.1\r\n"));
        assert!(request.contains("\r\naccept: image/*\r\n"));
    }
}

#[test]
fn color_mode_writes_ansi_and_stdout_errors_propagate() {
    let (url, server) = serve("200 OK", "", fixture(ImageFormat::Png));
    let mut stdout = Vec::new();
    run_ascii_cat(
        args(&["--color", "--columns", "4", "--rows", "2"]),
        &url,
        &mut stdout,
    )
    .unwrap();
    assert!(stdout.windows(6).any(|group| group == b"\x1b[38;2"));
    server.join().unwrap();

    struct Closed;
    impl Write for Closed {
        fn write(&mut self, _: &[u8]) -> io::Result<usize> {
            Err(io::ErrorKind::BrokenPipe.into())
        }
        fn flush(&mut self) -> io::Result<()> {
            Ok(())
        }
    }
    let (url, server) = serve("200 OK", "", fixture(ImageFormat::Png));
    assert!(run_ascii_cat(args(&[]), &url, &mut Closed).is_err());
    server.join().unwrap();
}

#[test]
fn file_outputs_have_the_requested_bytes_and_rendered_pixels() {
    let dir = tempfile::tempdir().unwrap();
    for (name, encoding, signature, format) in [
        ("ascii-cat", None, PNG, ImageFormat::Png),
        ("ascii-cat.jpg", None, JPEG, ImageFormat::Jpeg),
        ("ascii-cat.JPEG", None, JPEG, ImageFormat::Jpeg),
        ("ascii-cat.gif", None, GIF, ImageFormat::Gif),
        ("ascii-cat.jpeg.png", Some("gif"), GIF, ImageFormat::Gif),
        ("ascii-cat.unknown", Some("jpg"), JPEG, ImageFormat::Jpeg),
        ("ascii-cat.JPG", Some("png"), PNG, ImageFormat::Png),
        ("output.txt", Some("png"), PNG, ImageFormat::Png),
    ] {
        let path = dir.path().join(name);
        std::fs::write(&path, b"replace me").unwrap();
        let mut arguments = vec![
            "--output-file",
            path.to_str().unwrap(),
            "--columns",
            "4",
            "--rows",
            "2",
            "--renderer",
            "luminance",
            "--palette",
            " @",
        ];
        if let Some(encoding) = encoding {
            arguments.extend(["--encoding", encoding]);
        }
        let (url, server) = serve("200 OK", "", fixture(ImageFormat::Jpeg));
        let mut stdout = Vec::new();
        run_ascii_cat(args(&arguments), &url, &mut stdout).unwrap();
        server.join().unwrap();
        assert!(stdout.is_empty());
        let bytes = std::fs::read(path).unwrap();
        assert!(bytes.starts_with(signature), "{name}");
        assert_eq!(image::guess_format(&bytes).unwrap(), format);
        let decoded = image::load_from_memory_with_format(&bytes, format)
            .unwrap()
            .into_luma8();
        assert!(decoded.width() > 4 && decoded.height() > 2);
        assert!(decoded.pixels().any(|pixel| pixel.0[0] > 200), "{name}");
        assert!(decoded.pixels().any(|pixel| pixel.0[0] < 30), "{name}");
    }
}

#[test]
fn text_files_match_terminal_output_and_preserve_explicit_color() {
    let dir = tempfile::tempdir().unwrap();
    let source = fixture(ImageFormat::Png);
    for (name, encoding, color) in [
        ("output.txt", None, false),
        ("output", Some("text"), false),
        ("output.jpg", Some("TeXt"), true),
    ] {
        let path = dir.path().join(name);
        std::fs::write(&path, b"replace me").unwrap();
        let mut arguments = vec![
            "--columns",
            "4",
            "--rows",
            "2",
            "--renderer",
            "luminance",
            "--palette",
            " @",
        ];
        if color {
            arguments.push("--color");
        }
        let (url, server) = serve("200 OK", "", source.clone());
        let mut expected = Vec::new();
        run_ascii_cat(args(&arguments), &url, &mut expected).unwrap();
        server.join().unwrap();
        let text = std::str::from_utf8(&expected).unwrap();
        assert!(text.ends_with('\n'));
        assert_eq!(text.lines().count(), 2);
        assert_eq!(text.contains("\x1b["), color);

        arguments.extend(["--output-file", path.to_str().unwrap()]);
        if let Some(encoding) = encoding {
            arguments.extend(["--encoding", encoding]);
        }
        let (url, server) = serve("200 OK", "", source.clone());
        let mut stdout = Vec::new();
        run_ascii_cat(args(&arguments), &url, &mut stdout).unwrap();
        server.join().unwrap();
        assert!(stdout.is_empty());
        assert_eq!(std::fs::read(path).unwrap(), expected);
    }
}

#[test]
fn bad_response_never_replaces_destination() {
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("existing.txt");
    std::fs::write(&path, b"keep this").unwrap();
    for (status, headers, body) in [
        ("404 Not Found", "", b"missing".to_vec()),
        ("200 OK", "", b"not an image".to_vec()),
        (
            "200 OK",
            "Content-Length: 9999\r\n",
            fixture(ImageFormat::Png),
        ),
        ("200 OK", "", Vec::new()),
    ] {
        let (url, server) = serve(status, headers, body);
        let mut stdout = Vec::new();
        assert!(
            run_ascii_cat(
                args(&["--output-file", path.to_str().unwrap()]),
                &url,
                &mut stdout
            )
            .is_err()
        );
        server.join().unwrap();
        assert!(stdout.is_empty());
        assert_eq!(std::fs::read(&path).unwrap(), b"keep this");
        assert_eq!(std::fs::read_dir(dir.path()).unwrap().count(), 1);
    }
}

#[test]
fn invalid_output_extension_dimensions_and_palette_fail_before_fetching() {
    for arguments in [
        vec!["--output-file", "ascii-cat.webm"],
        vec!["--rows", "0"],
        vec!["--columns", "7681"],
        vec!["--columns", "7680", "--rows", "4320"],
        vec!["--palette", ""],
        vec!["--palette", "🐈"],
    ] {
        let message = run_ascii_cat(args(&arguments), "invalid URL", &mut Vec::new())
            .unwrap_err()
            .to_string();
        assert!(
            message.contains("extension") || message.contains("render dimensions"),
            "{message}"
        );
    }
}

#[test]
fn missing_and_directory_destinations_report_io_errors() {
    let dir = tempfile::tempdir().unwrap();
    for path in [
        dir.path().join("absent/ascii-cat.png"),
        dir.path().to_path_buf(),
    ] {
        let (url, server) = serve("200 OK", "", fixture(ImageFormat::Png));
        let mut stdout = Vec::new();
        assert!(
            run_ascii_cat(
                args(&["--output-file", path.to_str().unwrap(), "--encoding", "png"]),
                &url,
                &mut stdout
            )
            .is_err()
        );
        server.join().unwrap();
        assert!(stdout.is_empty());
        assert_eq!(std::fs::read_dir(dir.path()).unwrap().count(), 0);
    }
}
