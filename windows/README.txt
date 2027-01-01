Dream for Windows x64

Extract the entire ZIP and keep bin, lib and share together.
Run bin\dream_rx.exe for the receiver and bin\dream_tx.exe for the transmitter.
bin\cdream_rx.exe and bin\cdream_tx.exe are the same for the console.
If the Visual C++ runtime is missing, run bin\vc_redist.x64.exe.

The bundled SoapySDR modules support HackRF, LimeSDR (LMS7), PlutoSDR
and USRP (UHD). Install the appropriate Windows USB driver for your
device if needed.

In the transmitter, bin\dream_tx.exe, choose your programme audio under
Settings > Sound Card > Audio Input. Select your radio under
Settings > SDR output... or on the Output tab. Start transmits RF when
SDR output is enabled.

USRP firmware and FPGA images for UHD 4.10 are in share\uhd\images.
UHD loads the default images for USRP1, B100, B200 and B210 over USB.
USRP2 boots from an SD card. The included usrp2_fw.bin and usrp2_fpga.bin
are for preparing that card separately. Dream does not update the card.
See https://files.ettus.com/manual/page_usrp2.html for the Ettus instructions.
For other models, add the matching UHD 4.10 images to share\uhd\images.

From PowerShell in this folder, list the drivers and then the devices with
  .\bin\SoapySDRUtil.exe --info
  .\bin\SoapySDRUtil.exe --find

To check the UHD version, supported devices and active images directory, run
  .\bin\uhd_config_info.exe --version --enabled-components --images-dir
If another UHD installation takes precedence, run this in the same PowerShell
window before starting Dream from that window
  $env:UHD_IMAGES_DIR = (Resolve-Path .\share\uhd\images).Path

The driver packages come from https://conda.anaconda.org/conda-forge/win-64/
and USRP images from https://files.ettus.com/binaries/cache/ (UHD v4.10.0.0).
See share\sdr-packages.json for exact files and hashes and share\licenses
for the package licenses.
