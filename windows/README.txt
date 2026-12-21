Dream for Windows x64

Extract the entire ZIP and keep bin, lib and share together.
Run bin\dream.exe for the GUI or bin\cdream.exe for the console.
If the Visual C++ runtime is missing, run bin\vc_redist.x64.exe.

The bundled SoapySDR modules support HackRF, LimeSDR (LMS7), PlutoSDR
and USRP (UHD). Install the appropriate Windows USB driver for your
device if needed. UHD images are included for B200 and B210. For other
models, put the matching UHD 4.10 images in share\uhd\images.

From PowerShell in this folder, list the drivers and then the devices with
  .\bin\SoapySDRUtil.exe --info
  .\bin\SoapySDRUtil.exe --find

The driver packages come from https://conda.anaconda.org/conda-forge/win-64/
and USRP images from https://files.ettus.com/binaries/cache/ (UHD v4.10.0.0).
See share\sdr-packages.json for exact files and hashes and share\licenses
for the package licenses.
