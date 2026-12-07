use super::*;

fn parse(args: &[&str]) -> Args {
    Args::try_parse_from(std::iter::once("ascii-discovery").chain(args.iter().copied())).unwrap()
}

#[test]
fn defaults_to_local_discovery_and_standard_viewport() {
    let args = parse(&["cool-cat"]);
    let options = args.options().unwrap();
    assert_eq!(options.session, "cool-cat");
    assert_eq!(
        options.endpoint,
        Endpoint::Tcp {
            host: "127.0.0.1",
            port: DEFAULT_ACDS_PORT
        }
    );
    assert_eq!((options.columns, options.rows), (80, 24));
    assert_eq!(options.timeout, Duration::from_secs(30));
    assert_eq!(options.password, None);
    assert_eq!(options.media_route, MediaRoute::Auto);
}

#[test]
fn tcp_endpoint_preserves_ipv6_and_explicit_port() {
    let args = parse(&["a-session", "--acds-host", "::1", "--acds-port", "34567"]);
    assert_eq!(
        args.options().unwrap().endpoint,
        Endpoint::Tcp {
            host: "::1",
            port: 34567
        }
    );
}

#[test]
fn websocket_endpoint_preserves_path() {
    let args = parse(&["a-session", "--acds-url", "wss://localhost:8443/signal"]);
    assert_eq!(
        args.options().unwrap().endpoint,
        Endpoint::WebSocket {
            url: "wss://localhost:8443/signal"
        }
    );
}

#[test]
fn forwards_password_viewport_and_times() {
    let args = parse(&[
        "a-session",
        "--password",
        "with spaces",
        "--columns",
        "50",
        "--rows",
        "12",
        "--timeout",
        "10",
    ]);
    let options = args.options().unwrap();
    assert_eq!(options.password, Some("with spaces"));
    assert_eq!((options.columns, options.rows), (50, 12));
    assert_eq!(options.timeout, Duration::from_secs(10));
}

#[test]
fn rejects_missing_session_conflicting_endpoints_and_out_of_range_values() {
    for args in [
        &[][..],
        &[
            "a-session",
            "--acds-url",
            "ws://host",
            "--acds-host",
            "other",
        ],
        &["a-session", "--acds-port", "1000"],
        &["a-session", "--acds-host", "host", "--acds-port", "0"],
        &["a-session", "--columns", "23"],
        &["a-session", "--columns", "3841"],
        &["a-session", "--rows", "7"],
        &["a-session", "--rows", "2161"],
        &["a-session", "--timeout", "0"],
        &["a-session", "--timeout", "301"],
    ] {
        assert!(
            Args::try_parse_from(std::iter::once("ascii-discovery").chain(args.iter().copied()))
                .is_err(),
            "{args:?}"
        );
    }
}

#[test]
fn invalid_session_fails_before_capture() {
    for args in [&[""][..], &[" a-session"], &["a-session "], &["   "]] {
        assert!(
            run(&parse(args), Vec::new(), |_, _| panic!(
                "unexpected capture"
            ))
            .is_err()
        );
    }
}

#[test]
fn renders_exactly_one_frame_with_a_trailing_line_break() {
    for text in ["#@", "#@\n", "\x1b[31m█\x1b[0m\n"] {
        let mut output = Vec::new();
        run(&parse(&["a-session"]), &mut output, |options, camera| {
            assert_eq!(options.session, "a-session");
            assert_eq!(
                (camera.width(), camera.height(), camera.stride()),
                (320, 240, 960)
            );
            assert!(camera.pixels().windows(3).any(|pixel| pixel[0] != pixel[1]));
            Ok(Snapshot {
                columns: 2,
                rows: 1,
                text: text.into(),
            })
        })
        .unwrap();
        assert_eq!(
            output,
            format!("{}\n", text.trim_end_matches('\n')).as_bytes()
        );
    }
}

#[test]
fn capture_failure_writes_nothing() {
    let mut output = Vec::new();
    let error = run(&parse(&["a-session"]), &mut output, |_, _| {
        Err(ascii_chat::Error::InvalidDiscovery)
    })
    .unwrap_err();
    assert!(error.downcast_ref::<ascii_chat::Error>().is_some());
    assert!(output.is_empty());
}

struct BrokenOutput {
    fail_on_flush: bool,
}

impl Write for BrokenOutput {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        if self.fail_on_flush {
            Ok(bytes.len())
        } else {
            Err(io::ErrorKind::BrokenPipe.into())
        }
    }

    fn flush(&mut self) -> io::Result<()> {
        Err(io::ErrorKind::BrokenPipe.into())
    }
}

#[test]
fn propagates_write_and_flush_errors() {
    for fail_on_flush in [false, true] {
        let error = run(
            &parse(&["a-session"]),
            BrokenOutput { fail_on_flush },
            |_, _| {
                Ok(Snapshot {
                    columns: 1,
                    rows: 1,
                    text: "#".into(),
                })
            },
        )
        .unwrap_err();
        assert_eq!(
            error.downcast_ref::<io::Error>().unwrap().kind(),
            io::ErrorKind::BrokenPipe
        );
    }
}
