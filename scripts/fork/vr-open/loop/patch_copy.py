"""Changes to the test copy of ALVR (src/alvr-loop), so that both halves stay inside this PC:
they listen on 127.0.0.1 only, do not announce themselves on the network, and keep the stand-in
headset's settings file in a folder of ours. The original clone (src/alvr) is not touched."""
import pathlib

ROOT = pathlib.Path(r"D:\Pythia-VR-open\src\alvr-loop\alvr")


def change(file, old, new):
    p = ROOT / file
    s = p.read_text(encoding="utf-8")
    if new in s:
        return print("already", file)
    assert s.count(old) == 1, f"{file}: found {s.count(old)} times"
    p.write_text(s.replace(old, new), encoding="utf-8", newline="\n")
    print("changed", file)


change("sockets/src/lib.rs", "IpAddr::V4(Ipv4Addr::UNSPECIFIED)", "IpAddr::V4(Ipv4Addr::LOCALHOST)")
change("server_core/src/web_server.rs", "Ipv4Addr::UNSPECIFIED", "Ipv4Addr::LOCALHOST")
change("client_core/src/sockets.rs", "    daemon: ServiceDaemon,\n}", "    daemon: Option<ServiceDaemon>,\n}")
change("client_core/src/sockets.rs", "let daemon = ServiceDaemon::new()?;", "let daemon = None;")
change("client_core/src/sockets.rs", "        self.daemon.register(",
       "        let Some(daemon) = &self.daemon else {\n            return Ok(());\n        };\n        daemon.register(")
change("server_core/src/sockets.rs",
       "let mdns_receiver = ServiceDaemon::new()?.browse(alvr_sockets::MDNS_SERVICE_TYPE)?;",
       "let mdns_receiver = flume::unbounded().1;")
change("server_core/src/sockets.rs", "use mdns_sd::{Receiver, ServiceDaemon, ServiceEvent};", "use mdns_sd::{Receiver, ServiceEvent};")
change("client_core/src/storage.rs", "fn config_path() -> PathBuf {\n",
       "fn config_path() -> PathBuf {\n    if let Ok(dir) = std::env::var(\"PYTHIA_HEADSET_DIR\") {\n        return PathBuf::from(dir).join(\"session.json\");\n    }\n")
