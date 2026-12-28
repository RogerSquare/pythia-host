@echo off
rem Removes the WinUHid device. The driver package stays in Windows' driver store, as the
rem virtual screen driver's does.
pushd %~dp0
"%~dp0..\sudovda\nefconc.exe" --remove-device-node --hardware-id Root\WinUHid --class-guid "4d36e97d-e325-11ce-bfc1-08002be10318"

rem The certificate the installer had Windows trust for this driver.
if exist "winuhid.cer" (
    certutil -delstore root "Pythia local driver signing (this PC only)"
    certutil -delstore TrustedPublisher "Pythia local driver signing (this PC only)"
)
popd
