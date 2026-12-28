"""Changes to the copy of ALVR that becomes Pythia Host's own SteamVR driver (src/alvr-host).
The host's tray app writes its settings and starts and closes SteamVR, so the driver needs no
dashboard: it opens no web server, does not look for headsets on the network, and is a headset
to SteamVR from the start."""
import pathlib

ROOT = pathlib.Path(r"D:\Pythia-VR-open\src\alvr-host\alvr")


def change(file, old, new):
    p = ROOT / file
    s = p.read_text(encoding="utf-8")
    if new in s:
        return print("already", file)
    assert s.count(old) == 1, f"{file}: found {s.count(old)} times"
    p.write_text(s.replace(old, new), encoding="utf-8", newline="\n")
    print("changed", file)


# What is read at the start is what is in use: only a headset that differs from it needs a restart.
change("server_core/src/lib.rs", """    // This ensures that the session is written to disk
    SESSION_MANAGER.write().session_mut();
""", """    // This also ensures that the session is written to disk
    let mut manager = SESSION_MANAGER.write();
    let hash = connection::compute_restart_settings_hash(
        &manager.session().steamvr_hmd_init_config,
        manager.settings(),
    );
    manager.session_mut().restart_settings_hash = hash;
""")
change("server_core/src/lib.rs", """        webserver_runtime.spawn({
            let connection_context = Arc::clone(&connection_context);
            async move { alvr_common::show_err(web_server::web_server(connection_context).await) }
        });
""", """        // No web server: any program on the PC could change the settings through it.
        let _ = web_server::web_server;
""")
change("server_core/src/sockets.rs",
       "let mdns_receiver = ServiceDaemon::new()?.browse(alvr_sockets::MDNS_SERVICE_TYPE)?;",
       "let mdns_receiver = flume::unbounded().1;")
change("server_core/src/sockets.rs", "use mdns_sd::{Receiver, ServiceDaemon, ServiceEvent};", "use mdns_sd::{Receiver, ServiceEvent};")
change("server_openvr/src/lib.rs", "early_hmd_initialization: !dashboard_processes.is_empty(),",
       "early_hmd_initialization: dashboard_processes.is_empty(),")
