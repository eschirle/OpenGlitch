GLITCHGYE 1.0.0
by Gyes Productions


REQUIREMENTS

  - A Mac with Apple Silicon (M1 or later)
  - macOS 26 or later
  - A DAW that loads VST3 or Audio Unit (AU) plugins

This plugin was built for Apple Silicon Macs running macOS 26. It might not work on Intel Macs and isn't expected to work on older versions of macOS. The installer
checks for both and stops if your Mac doesn't match.


INSTALL

Unzip the download first, and keep all the files together in one folder.

  1. Open Terminal (press Cmd+Space, type Terminal, press Return).
  2. Type the word bash followed by a space. Don't press Return yet.
  3. Drag "Install GlitchGye.command" from the unzipped folder into the
     Terminal window, then press Return.
  4. If macOS asks whether Terminal may access your Downloads folder, click
     Allow.
  5. When it says "Done", restart your DAW. If GlitchGye doesn't show up,
     rescan your plugins.


OR INSTALL BY DOUBLE-CLICKING `Install GlitchGye.command`

macOS blocks this the first time, because the installer isn't registered with
Apple. To allow it:

  1. Double-click "Install GlitchGye.command". When the warning appears, click
     Done (not Move to Trash).
  2. Open System Settings > Privacy & Security, scroll down and click
     Open Anyway, then confirm.


WHAT THE INSTALLER DOES

It copies the two plugins into your own plugin folders, replacing any older
version of GlitchGye there:

  ~/Library/Audio/Plug-Ins/VST3/GlitchGye.vst3
  ~/Library/Audio/Plug-Ins/Components/GlitchGye.component

It then clears the "downloaded from the internet" mark from those copies, so
your DAW can load them. It doesn't need your password. You can open the script
in TextEdit to read it first.


UNINSTALL

Delete the two files listed above. In Finder, choose Go > Go to Folder and
paste ~/Library/Audio/Plug-Ins to find them.


LICENSE AND SOURCE CODE

GlitchGye is free software under the GNU General Public License v3 (see the
LICENSE file) and comes with no warranty. Source code:

  https://github.com/eschirle/OpenGlitch
