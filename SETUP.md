# Setting Russet up

## What you need

- Linux on an x86-64 computer with 16 GB of memory and a Vulkan graphics card.
- A drive with **about 65 GB free** while installing. Some 40 GB stay in use, plus what you add in macOS.
- That drive must use a Linux file system: **ext4, Btrfs or XFS**. exFAT, FAT, NTFS and network folders cannot hold
  macOS's files, and Russet says so when you choose one.

## 1. Get Russet

### NixOS or Nix (best on NixOS)

This needs your commit of Russet on GitHub. To try it without installing:

```sh
nix run github:audixdev/Russet
```

To install it, add this to your system's flake, then rebuild:

```nix
inputs.russet.url = "github:audixdev/Russet";
# and in the configuration:
environment.systemPackages = [ inputs.russet.packages.x86_64-linux.default ];
```

From this folder, committed or not:

```sh
tools/nix-build.sh russet
```

The last line it prints is a folder; start `bin/russet` in it.

### AppImage

Make the file executable and open it. **Add to app menu** puts Russet among your apps, with its icon; Settings takes it out
again. If you move the file, add it again. To build it yourself: `tools/nix-build.sh appimage`.

On NixOS with `programs.appimage.binfmt`, NixOS unpacks every AppImage into `~/.cache/appimage-run` first: some 2.3 GB
on the drive with your home folder, once for each version. The Nix package has no such copy.

## 2. Put macOS on an external SSD

Only macOS goes on the SSD; Russet itself stays where Nix or you put it.

1. **Connect the SSD** and see where it is and what file system it has:

   ```sh
   lsblk -o NAME,SIZE,FSTYPE,LABEL,MOUNTPOINTS
   ```

   These steps use `/mnt/ssd`; put your own path in its place. The path may have no comma or colon.

2. **Make a folder on it.** The dot at the start keeps your desktop's file search out of macOS's many files:

   ```sh
   mkdir /mnt/ssd/.russet
   ```

   "Permission denied" means the drive belongs to root. Make the folder once with
   `sudo install -d -o "$USER" /mnt/ssd/.russet`.

3. **Open Russet** and choose **Install macOS...**. Set the first folder; the second follows it
   unless you choose another one yourself:

   | Field | Folder |
   | --- | --- |
   | macOS and its data | `/mnt/ssd/.russet` |
   | Download to | `/mnt/ssd/.russet/firmware` |

   With an IPSW you already have, choose **Use an IPSW I have** instead. It must be macOS 27.3.1 (26C91).

4. Choose **Install**. The page shows the space needed and what is free. **Cancel** keeps what was downloaded.

Everything is then on the SSD: macOS, your files in it, and its caches. Only the small settings file stays on the
laptop, in `~/.config/russet`.

### Living with an external drive

- **Connect it before you open Russet.** If it is missing, Russet says so and offers **Look again**. Nothing is lost.
- **Shut macOS down before you unplug it.** Pulling it out while macOS runs can damage the files in macOS.
- **Keep its path the same.** If the drive appears somewhere else, see "Move macOS" below.
- **Use a USB 3 port and cable.** macOS reads its programs from this drive all the time. Russet says so when the drive
  is on a USB 2 connection.

## 3. Use it

Choose **Launch macOS**. The first start takes about two minutes; the screen shows the step it is at and the
time so far. Log in as **Darwin** with the password `darwin`. The first login takes up to two minutes more; from a slow
drive, both take longer. Later starts are much faster.

| To do this | Do this |
| --- | --- |
| Get keyboard and mouse back | Ctrl+Alt+G (Settings has other choices) |
| Give them to macOS again | Click in the macOS window |
| Command, Option | Meta (Windows key), Alt; Settings can swap them |
| Stop macOS | Shut down in the Apple menu, or close the window |

Ctrl+Alt+G works even when macOS hangs. Linux keeps a few keys for itself: Ctrl+Alt+F1 to F12, the power button, Alt+SysRq,
and touchpad swipes with three or more fingers.

macOS uses 7 to 10 GB of memory. On a computer with 16 GB, close big programs, such as a browser with many tabs, before you start it. Russet warns
when less than 7 GB are free.

## Move macOS to another drive

With macOS shut down, copy the whole folder, then point Russet at the copy:

```sh
cp -a ~/.local/share/russet /mnt/ssd/.russet
```

- `/mnt/ssd/.russet` must not exist yet, or the copy lands inside it.
- One message is expected: "Permission denied" for `machines/default/work/work`, an empty folder. Any other is a problem.
- Don't use `rsync` or a file manager: files you deleted in macOS would come back.

In `~/.config/russet/settings.ini`, set `data_folder` and `installed_in` to the new folder. Start macOS once from there
before you delete the old folder.

## Remove it

**Settings > Remove macOS...** has two choices:

- **macOS only**: removes the installed system and keeps your files and apps in it for the next install.
- **Everything**: removes all of it, and Russet's settings.

Russet deletes only folders it made itself. Then remove Russet: take it out of your flake, or delete the AppImage.

## If something goes wrong

| What you see | What to do |
| --- | --- |
| Not enough free space | Free some, or choose another drive for one of the two folders |
| The drive "cannot hold macOS's files" | It is exFAT, FAT or NTFS. Formatting it as ext4 **erases it**: copy your files off first |
| macOS hangs | Ctrl+Alt+G, then close the window. If it does not end in 20 seconds, Russet ends it |
| The picture is wrong or slow | Choose the other graphics card in Settings |
| Anything else | **Open logs** and **Copy report** in the error window. The logs are in `machines/default/logs` in the folder for macOS |
