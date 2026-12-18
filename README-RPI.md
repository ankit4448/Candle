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

After installation and after completing the first-time Maintenance Mode provisioning in section 8:

- Open the Raspberry Pi applications menu and select **Return to Smart PCB CNC (Engineer)**. It asks for the engineer password and opens the machine interface full-screen.
- For engineering diagnostics only, a terminal launch is also available:

```bash
makediy
```

For the first hardware test, use a normal Raspberry Pi desktop session. Automatic kiosk startup will be configured later after the Raspberry Pi installation is verified.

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

## 8. Maintenance Mode: first-time password provisioning

The Maintenance button is available under **Settings**. The authentication backend is a separate root-owned systemd service; the Qt interface does not store the engineer password or its hash.

### First-time setup

After installing the package, add the Raspberry Pi desktop user to the authentication socket group (the online installer does this for the invoking user):

```bash
sudo usermod -aG smartpcb-maintenance "$USER"
```

Sign out of Raspberry Pi OS and sign in again, or reboot, so the new group membership applies to the desktop session.

Run the one-time provisioning utility from Terminal:

```bash
sudo /usr/sbin/smart-pcb-cnc-maintenance-setup
```

At both hidden prompts, enter the initial engineer password selected by the machine owner exactly, then confirm it. Keyboard input is not echoed. Do not put the password in the command, shell history, environment variables, or a text file.

The provisioner generates a fresh 32-byte random salt and stores only a PBKDF2-HMAC-SHA256 hash (600,000 iterations) in:

```
/etc/smart-pcb-cnc/maintenance-auth.json
```

The directory is root-owned with mode `0700`; the hash file is root-owned with mode `0600`. The authentication service checks these permissions and fails closed if they are weakened. The service stores failed-attempt counters separately under `/var/lib/smart-pcb-cnc/`; five incorrect attempts within 15 minutes trigger a 15-minute lockout for that Linux user. Passwords are not written to application or service logs.

Check provisioning and service permissions:

```bash
systemctl status smart-pcb-cnc-maintenance-auth.service
sudo stat -c '%U:%G %a %n' /etc/smart-pcb-cnc /etc/smart-pcb-cnc/maintenance-auth.json
id -nG
```

Expected ownership/modes are `root:root 700` for the directory and `root:root 600` for the JSON hash file.

To replace the password later, use the root-only provisioner:

```bash
sudo /usr/sbin/smart-pcb-cnc-maintenance-setup --replace
```

### Entering and leaving Maintenance Mode

1. In MakeDIY, open **Settings → MAINTENANCE**.
2. Confirm that the CNC is idle, the spindle is OFF, and no job, homing, probing, area-check, or tool-change sequence is active.
3. Enter the engineer password in the masked prompt.
4. After backend verification, MakeDIY closes cleanly and exposes the Raspberry Pi desktop. The GRBL serial connection is closed; this does not switch off the external motor-driver power supply.
5. On the desktop, launch **Return to Smart PCB CNC (Engineer)** from the applications menu. It opens the machine UI full-screen directly, without asking for the engineer password again.

A desktop shortcut can be placed on the desktop with:

```bash
mkdir -p ~/Desktop
cp /usr/share/applications/smart-pcb-cnc.desktop ~/Desktop/
chmod +x ~/Desktop/smart-pcb-cnc.desktop
```

The return launcher uses `makediy --maintenance-return` and bypasses only the Desktop-to-Kiosk password prompt. Kiosk-to-Desktop remains protected by the engineer password check in MakeDIY and the root-owned authentication service. Other direct desktop/terminal launches without a trusted startup argument retain the existing authentication gate. The ARM64 package installs `/etc/xdg/autostart/smart-pcb-cnc-kiosk.desktop`, which starts `makediy --kiosk` full-screen when the graphical desktop session begins. For cold boot, the machine account must have graphical desktop auto-login enabled; the kiosk autostart runs after that session starts. The window close button and `Alt+F4` retain their existing protection. Do not run MakeDIY with `sudo`.

If authentication reports that the service is unavailable, check that the service is active and that the logged-in desktop session has the `smartpcb-maintenance` group. Group membership changes require signing out and signing in again.

## 9. Updating after future customizations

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

## 10. Features that still need Raspberry Pi integration/testing

These items are intentionally not marked complete until they are tested on the actual Pi:

- **Maintenance Mode on hardware:** verify first-time password provisioning, the root-owned authentication service, password-protected Kiosk-to-Desktop hand-off, and password-free Desktop-to-Kiosk return on the actual Pi.
- **Shutdown Machine:** confirm that the application can request a full Raspberry Pi OS shutdown under the normal desktop user. The UI code requests an operating-system shutdown; it does not cut power to the external CNC motor-driver supply.
- **Kiosk boot:** confirm graphical desktop auto-login and the packaged system-wide autostart open the Smart PCB CNC interface full-screen after cold boot without an engineer password prompt.
- **Touchscreen validation:** on-screen keyboard, touch sizing, display orientation, and all popup dialogs.
- **Machine validation:** Arduino serial connection, native G-code visualizer/OpenGL, jog, Z-Probe, Height Map, Start/Pause/Resume/Abort.

The Maintenance Mode code and secure provisioning path are included. Keep the physical cold-boot, Kiosk-to-Desktop, Desktop-to-Kiosk, and post-return reboot checks marked pending until they have been executed on the actual machine.

## 11. Development and troubleshooting

- Make Linux/Raspberry Pi changes only in `smart-pcb-cnc-rpi-linux`.
- Keep the Windows branch unchanged.
- The GitHub Actions run is the authoritative ARM64 build result. A successful package build does not by itself prove that the touchscreen, USB serial connection, probing, or machine motion works on the physical CNC.
- If a build fails, open the failed **Smart PCB CNC / Raspberry Pi ARM64** run and inspect the first failing step and its logs.
- If the application does not open, launch `makediy` from a desktop Terminal and copy the error output.
- If the serial port cannot open, verify `dialout` membership and that the Arduino appears under `/dev/ttyUSB*` or `/dev/ttyACM*`.
- Do not change the Windows workflow or the existing hotspot service to fix an ARM64 build issue.

GitHub branch:
https://github.com/ankit4448/Candle/tree/smart-pcb-cnc-rpi-linux
