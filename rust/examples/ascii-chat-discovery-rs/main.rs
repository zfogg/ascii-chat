use std::{
    error::Error,
    io::{self, Write},
    process::ExitCode,
    time::Duration,
};

use ascii_chat::{
    RgbFrame,
    discovery::{DEFAULT_ACDS_PORT, Endpoint, MediaRoute, Snapshot, SnapshotOptions, snapshot},
    options::Pattern,
    video::TestPattern,
};
use clap::Parser;

const PROGRAM_NAME: &str = env!("CARGO_BIN_NAME");

#[derive(Parser)]
#[command(
    name = PROGRAM_NAME,
    about = "Join a discovery call and print one ASCII video frame"
)]
struct Args {
    /// Session string printed by the host.
    session: String,
    /// Native TCP discovery server address.
    #[arg(long, conflicts_with = "acds_url")]
    acds_host: Option<String>,
    /// Native TCP discovery port.
    #[arg(long, requires = "acds_host", value_parser = clap::value_parser!(u16).range(1..))]
    acds_port: Option<u16>,
    /// WebSocket discovery server URL.
    #[arg(long)]
    acds_url: Option<String>,
    /// Use TCP to reach a host that discloses its address.
    #[arg(long)]
    direct_tcp: bool,
    /// Password for a protected call.
    #[arg(long)]
    password: Option<String>,
    /// Width in terminal cells.
    #[arg(long, default_value_t = 80, value_parser = clap::value_parser!(u16).range(24..=3840))]
    columns: u16,
    /// Height in terminal cells.
    #[arg(long, default_value_t = 24, value_parser = clap::value_parser!(u16).range(8..=2160))]
    rows: u16,
    /// Timeout budget in seconds for discovery and a frame.
    #[arg(long, default_value_t = 30, value_parser = clap::value_parser!(u64).range(1..=300))]
    timeout: u64,
}

impl Args {
    fn options(&self) -> Result<SnapshotOptions<'_>, Box<dyn Error>> {
        let timeout = Duration::from_secs(self.timeout);
        let name = self.session.trim();
        if name.is_empty() || name != self.session {
            return Err(
                "session string must be nonempty and contain no surrounding whitespace".into(),
            );
        }
        let endpoint = match &self.acds_url {
            Some(url) => Endpoint::WebSocket { url },
            None => Endpoint::Tcp {
                host: self.acds_host.as_deref().unwrap_or("127.0.0.1"),
                port: self.acds_port.unwrap_or(DEFAULT_ACDS_PORT),
            },
        };
        Ok(SnapshotOptions {
            endpoint,
            media_route: if self.direct_tcp {
                MediaRoute::DirectTcp
            } else {
                MediaRoute::Auto
            },
            session: name,
            password: self.password.as_deref(),
            columns: self.columns,
            rows: self.rows,
            timeout,
        })
    }
}

fn main() -> ExitCode {
    match run(&Args::parse(), io::stdout().lock(), snapshot) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("{PROGRAM_NAME}: {error}");
            if let Some(ascii_chat::Error::Native { code, .. }) = error.downcast_ref()
                && let Some(details) = ascii_chat::diagnostics::pending()
                    .into_iter()
                    .find(|details| details.code == *code && !details.message.is_empty())
            {
                eprintln!("{}", details.message);
            }
            ExitCode::FAILURE
        }
    }
}

fn run(
    args: &Args,
    mut output: impl Write,
    capture: impl FnOnce(SnapshotOptions<'_>, RgbFrame<'_>) -> Result<Snapshot, ascii_chat::Error>,
) -> Result<(), Box<dyn Error>> {
    let options = args.options()?;
    let mut source = TestPattern::new(320, 240)?;
    let camera = source.render(Pattern::Standard, Duration::ZERO, false)?;
    let frame = capture(options, camera)?;
    output.write_all(frame.text.as_bytes())?;
    if !frame.text.ends_with('\n') {
        output.write_all(b"\n")?;
    }
    output.flush()?;
    Ok(())
}

#[cfg(test)]
mod tests;
