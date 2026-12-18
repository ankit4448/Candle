# Smart PCB CNC – Raspberry Pi Installation

This branch contains the Raspberry Pi/Linux packaging and installation workflow for the Smart PCB CNC application. The Windows development branch remains separate and is not modified by Linux-specific work.

The application is still the same C++/Qt application and retains the Candle/GRBL backend. This is an ARM64 Linux build and packaging path, not a Python or web-app rewrite.

## 1. Supported Raspberry Pi setup

- Raspberry Pi 4 Model B (4 GB) or newer.
- **64-bit** Raspberry Pi OS based on Debian Bookworm or Trixie.
- HDMI touchscreen at 1024×600.
- Working OpenGL graphics driver.
- A normal desktop user session for the first launch.

The package is ARM64 only. Do not use a 32-bit (armhf) Raspberry Pi OS image.

Check the OS architecture on the Pi:

```bash
dpkg --print-architecture
uname -m
cat /etc/os-release
```

Expected architecture values are `arm64` and `aarch64`.

## 2. How the Linux build is produced

The workflow is:

1. Changes are made directly in the `smart-pcb-cnc-rpi-linux` branch.
2. A push to that branch automatically starts **Smart PCB CNC / Raspberry Pi ARM64** in GitHub Actions. It can also be started manually from the Actions page.
3. GitHub builds natively on an ARM64 runner using a Debian Bookworm build environment.
4. The workflow checks the output executable architecture and linked libraries, creates an ARM64 `.deb` installer, and uploads it as an Actions artifact.
5. A successful build is also published as the latest Raspberry Pi installer in GitHub Releases.

The build environment is deliberately based on Bookworm so the binary uses a compatible glibc baseline for both Bookworm and Trixie. The package declares alternative names for Qt libraries that were renamed in Trixie.

**The Raspberry Pi does not compile the C++ source code.** Compilation happens in GitHub Actions.

## 3. First installation

Before installing, make sure the Raspberry Pi has internet access for downloading the installer and resolving any missing system packages.

Open Terminal on the Raspberry Pi and run this one command:

```bash
curl -fsSL https://raw.githubusercontent.com/ankit4448/Candle/smart-pcb-cnc-rpi-linux/scripts/install-or-update-rpi.sh | bash
```

The script checks that the system is 64-bit ARM and is running Bookworm or Trixie, downloads the latest successful Raspberry Pi package, asks for administrator permission, and installs it. It does not format the SD card or reinstall Raspberry Pi OS.

If the GitHub Actions build has not completed successfully yet, wait until the first successful build is published and run the command again.

### Offline/manual installation

If the Pi does not have internet access:

1. Download `smart-pcb-cnc-rpi-arm64.deb` from the successful workflow artifact or the latest Raspberry Pi build release using the laptop.
2. Copy the file to the Pi using a USB drive.
3. Open Terminal in the folder containing the package and run:

```bash
sudo apt install ./smart-pcb-cnc-rpi-arm64.deb
```

The installer needs internet access to download any dependencies that are not already installed.

## 4. How to open the application

After installation:

- Open the Raspberry Pi applications menu and select **Smart PCB CNC**; or
- Open a Terminal and run:

```bash
makediy
```

For the first test, launch it from the normal desktop session. Automatic kiosk startup/full-screen launch will be configured later after the Raspberry Pi installation is verified.

## 5. USB connection permission

The desktop user needs permission to access the Arduino USB serial port. Check whether the user is in the `dialout` group:

```bash
groups
```

If `dialout` is missing, add the current desktop user once:

```bash
sudo usermod -aG dialout "$USER"
```

Then sign out and sign in again (or reboot). Do not run the CNC application as root.

## 6. Laptop hotspot upload and FILE page

The application uses the existing Raspberry Pi Jobs folder:

```
~/CNC/Jobs
```

The existing `pcb-upload.service` hotspot upload portal must be running under the **same Linux user account** that launches Smart PCB CNC. Both services must therefore use the same home directory.

The expected customer workflow is:

1. Start the Raspberry Pi hotspot `Smart-PCB-CNC`.
2. Connect the laptop to that Wi-Fi network.
3. Open the upload page at `http://10.42.0.1:8080` (it may open automatically).
4. Upload a supported G-code file.
5. Open the Smart PCB CNC FILE page. The uploaded file should appear from `~/CNC/Jobs`.
6. Press **Load**. The application loads the selected G-code and moves to JOG; position the tool and set the work origin, then go to JOB to run it.
7. Press **Delete** on the FILE page to remove a job from the Pi Jobs folder after confirmation. Active-job protection remains in place.

The upload server is a separate existing service; this application package does not replace or reinstall it. Its service name is expected to be `pcb-upload.service`.

Check its status with:

```bash
systemctl status pcb-upload.service
```

If an uploaded file does not appear, first verify that the upload service and the GUI application are running as the same Linux user and that the file exists in that user's `~/CNC/Jobs` folder.


## 7. USB pen-drive transfer on the FILE page

The Smart PCB CNC FILE page detects USB mass-storage devices and lists supported G-code files from their mounted filesystems. If a supported filesystem is not mounted yet, the application requests a mount through UDisks2 using the logged-in desktop user's PolicyKit authorization. It does not assume a fixed `/media/username` mount path and does not run the GUI as root.

Supported extensions match the internal Jobs list:

`.nc`, `.gcode`, `.ngc`, `.tap`, `.txt`, `.gc`, `.cnc`

To transfer a file:

1. Insert the USB pen drive into a Raspberry Pi USB host port.
2. Open FILE and select the detected USB drive. Multiple USB drives can be selected from the drive list.
3. Press **COPY TO MACHINE** beside the required G-code file.
4. The application copies the file into `~/CNC/Jobs`. It never runs G-code directly from removable media.
5. The copy is written atomically. The file appears in the internal Jobs list only after the full copy has been committed. Duplicate names receive a unique suffix; existing files are not overwritten.
6. Use **SAFE EJECT** before physically removing the pen drive. Safe eject is disabled during a copy and unmounts the USB filesystems before requesting UDisks2 drive power-off.

If the USB drive is removed during a copy, the temporary destination is cancelled and the incomplete file is not added to the Jobs list. The existing Wi-Fi upload portal and internal Jobs files continue to work when no USB drive is connected.

The ARM64 package includes the `udisks2` and `util-linux` runtime dependencies. Mount/eject authorization depends on the Raspberry Pi desktop session and its PolicyKit configuration. Do not launch MakeDIY with `sudo`.

## 8. Updating after future customizations

Future Linux code changes will be made on this branch. Each new commit automatically builds a new ARM64 package and publishes it as the latest Raspberry Pi installer after a successful build.

To update the installed application, close Smart PCB CNC and run the same one-line command again:

```bash
curl -fsSL https://raw.githubusercontent.com/ankit4448/Candle/smart-pcb-cnc-rpi-linux/scripts/install-or-update-rpi.sh | bash
```

The script installs the new package over the existing version. It does not delete:

- `~/CNC/Jobs`
- `~/CNC/active_job.txt`
- the user's Smart PCB CNC settings in the home directory
- the existing hotspot/upload service

You do not need to clone the repository, compile on the Pi, or reinstall Raspberry Pi OS for normal application updates.

For an offline Pi, download the new `.deb` on the laptop, copy it to the Pi, and use the offline installation command in section 3.

## 9. Features that still need Raspberry Pi integration/testing

These items are intentionally not marked complete until they are tested on the actual Pi:

- **Maintenance mode:** engineer authentication, opening the underlying Raspberry Pi desktop, and securely returning to the machine UI.
- **Shutdown Machine:** confirm that the application can request a full Raspberry Pi OS shutdown under the normal desktop user. The UI code requests an operating-system shutdown; it does not cut power to the external CNC motor-driver supply.
- **Kiosk boot:** manufacturer splash/logo followed by the Smart PCB CNC interface without exposing the normal desktop to the customer.
- **Touchscreen validation:** on-screen keyboard, touch sizing, display orientation, and all popup dialogs.
- **Machine validation:** Arduino serial connection, native G-code visualizer/OpenGL, jog, Z-Probe, Height Map, Start/Pause/Resume/Abort.

Do not expose Maintenance or customer kiosk mode as complete until the authentication, privilege boundary, recovery path, and full power-off behaviour have been tested on the Pi.

## 10. Development and troubleshooting

- Make Linux/Raspberry Pi changes only in `smart-pcb-cnc-rpi-linux`.
- Keep the Windows branch unchanged.
- The GitHub Actions run is the authoritative ARM64 build result. A successful package build does not by itself prove that the touchscreen, USB serial connection, probing, or machine motion works on the physical CNC.
- If a build fails, open the failed **Smart PCB CNC / Raspberry Pi ARM64** run and inspect the first failing step and its logs.
- If the application does not open, launch `makediy` from a desktop Terminal and copy the error output.
- If the serial port cannot open, verify `dialout` membership and that the Arduino appears under `/dev/ttyUSB*` or `/dev/ttyACM*`.
- Do not change the Windows workflow or the existing hotspot service to fix an ARM64 build issue.

GitHub branch:
https://github.com/ankit4448/Candle/tree/smart-pcb-cnc-rpi-linux
