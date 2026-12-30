WCX-Observer 2.2
===================

`Русский <https://github.com/nr084/wcx-observer/blob/main/docs/RU.rst>`_  ·  `Website <https://nr084.github.io/wcx-observer/>`_  ·  `Download ZIP (Windows x86 / x64) <https://github.com/nr084/wcx-observer/releases/latest/download/wcx_Observer_2.2.zip>`_  ·  `Acknowledgements <#acknowledgements>`__

`Download ZIP for Windows XP SP3 (x86 and x64) <https://github.com/nr084/wcx-observer/releases/latest/download/wcx_Observer_2.2_winxp.zip>`_ — The archive contains x86 and x64 modules. The x86 module requires SSE2. Tested on modern Windows only.

Read-only plugin · Total Commander

Browse installers, disk images and archives in Total Commander. Extract individual files without running setup or mounting a drive.

Open the ZIP in Total Commander and confirm installation. Keep the suggested extension Observer. Existing archive associations stay in place.

- **Ctrl+PgDn** — Open by content
- **F3** — View a file
- **F5** — Extract selection
- **Alt+F7** — Search inside archives

Select an EXE and use Ctrl+PgDn. Pressing Enter can run the installer. For Alt+F7, enable searching in archives.

Format reference
-------------------

`Windows installers <https://nr084.github.io/wcx-observer/#windows>`_  ·  `Linux packages <https://nr084.github.io/wcx-observer/#linux>`_  ·  `Optical media <https://nr084.github.io/wcx-observer/#optical>`_  ·  `Disk images & volumes <https://nr084.github.io/wcx-observer/#volumes>`_  ·  `Mail & documents <https://nr084.github.io/wcx-observer/#mail>`_  ·  `Game archives <https://nr084.github.io/wcx-observer/#games>`_  ·  `Archives & debug data <https://nr084.github.io/wcx-observer/#other>`_  ·  `Reader limits <https://nr084.github.io/wcx-observer/#limits>`_

Windows installers
---------------------

**MSIX · APPX**

ZIP and ZIP64 packages with Store or Deflate. Browse resources and files, or view AppxManifest.xml with F3. The plugin does not verify publisher signatures.

**MSIXBundle · AppxBundle**

Browse the bundle manifest and individual packages. Extract the MSIX or APPX for your CPU architecture and open it separately to reach its files.

**MSI · MSM**

Windows Installer opens the database read-only. Streams contains binary streams. Property, Directory, Component, File and Media tables appear as TSV when present. Embedded CABs up to 128 MiB may expand into Cabinet-N. Open external cabinets separately. Installation paths are not reconstructed.

**Microsoft CAB**

Standalone MSCF cabinets and CAB data inside PE files. Reconstructs directory paths and supports stored blocks, MSZIP, LZX, reserve fields, UTF-8 names and cabinet continuation metadata. The EXE reader attempts up to 16 nested CABs with a combined 512 MiB budget.

**InstallShield**

Cabinets v3, v5, v6–16 and v17+, plain and encrypted self-extracting EXEs. Decodes DCL, both ZData block layouts and zlib. Large type-6 SFX entries can stream to disk. Encrypted entries can be extracted if stored uncompressed. Entries using both encryption and compression are listed only.

**Advanced Installer**

Reads the ADVINSTSFX directory in EXE files with 32-bit offsets. For a CAB over 128 MiB, extract it with F5 and open the copy with Ctrl+PgDn.

**NSIS**

Detects the Nullsoft header after the PE sections and delegates the archive to the built-in 7-Zip 26.06 NSIS reader. The installer script never runs.

**install4j**

Reads the embedded archive table in the executable. Handles PK archives and selected LZMA layouts. Available files depend on the launcher version.

**VISE · ESIV**

Extracts the first group of support files. The installation script and the complete set of installed files remain unavailable.

**Wise Installer**

Looks for the .WISE section, ZIP structures and Deflate streams with CRC checks. Recovered files can have generated names.

**Setup Factory**

Selected layouts from versions 5–9. Reads support files and some irsetup.dat records. Decoders include DCL, LZMA and LZMA2. An unknown script layout can leave only payload.bin.

**CreateInstall · Gentee GEA**

Standalone or embedded GEA 1.0 archives. Extracts stored and LZGE data. Solid and PPMd archives have limited support. A .packed suffix means the data is still compressed.

Linux packages
-----------------

**Debian DEB 2.0**

Reads ar members when debian-binary is first and declares version 2.0. Open control.tar.\* for metadata and scripts or data.tar.\* for installed files. The original compression is preserved. Extract the member and open it with a suitable TAR reader.

**RPM**

Header fields appear in info.txt (up to 8,191 bytes). The original payload.cpio stream may be raw, gzip, XZ, Zstandard, bzip2 or LZMA. Raw and gzip CPIO also support browsing inside payload. Remove other compression layers separately.

**RPM · CPIO**

Above 16 MiB packed or unpacked, or over 8,192 size records, the reader tries to list files from header tables. Limits are 50,000 entries, 16 MiB of tables and 16 GiB including CPIO overhead. First access validates CPIO. For gzip, TEMP must hold the full decoded archive until close. If indexing fails, extract the original stream.

**CPIO · CPIO.GZ**

Reads newc, crc and odc directories, regular files and hard links. Supports UTF-8 paths and byte-sum checking for crc. Skips symlinks and devices. Standalone .cpio.gz expands in memory up to 256 MiB. Raw CPIO has no gzip buffer limit.

**Alpine APK v2**

Splits gzip members into optional signature.tar.gz, control.tar.gz with .PKGINFO, and data.tar.gz. Supports PAX headers and TAR segments without final zero blocks. Each service stream can expand to 16 MiB. Excludes APK v3 (ADB) and Android applications.

**AppImage**

Type 1 exposes the complete file as filesystem.iso when the AI marker and ISO descriptor are present. Type 2 splits runtime.elf from filesystem.squashfs using the section table in a little-endian ELF32 or ELF64. See info.txt for image metadata.

**Snap · SquashFS 4.0**

The hsqs superblock supplies compression, block size and inode count for info.txt. Extract filesystem.squashfs without outer padding and use a SquashFS reader to inspect meta/snap.yaml. The superblock alone cannot identify a Snap package.

**Flatpak · OSTree**

Single-file bundles expose info.txt, ref.txt and optional metadata.ini, origin.txt and inline delta parts. XZ parts lose their leading marker byte. Others stay binary. Up to 1,024 parts and 4,096 dictionary entries. The application tree is not rebuilt from the delta.

Optical media
----------------

**ISO 9660 · High Sierra**

Levels 1–3, multi-extent files, interleaved data and 512, 1,024 or 2,048-byte logical blocks. Hides the trailing file version “;1”. Reads the ISO 9660:1999 version 2 descriptor and basic High Sierra CD-ROM layouts. Hybrid partitions are not listed separately.

**Joliet · Rock Ridge**

All three Joliet levels with UCS-2 names. Rock Ridge supports long UTF-8 names, CE continuation areas, CL/RE directory relocation and ZF zisofs decompression. Skips symlinks and POSIX permissions. Tree preference is UDF, Rock Ridge, Joliet or ISO 9660:1999, then base ISO.

**UDF · UDF Bridge**

For ISO/UDF with BEA01 or NSR0 at offset 32,769, the 7-Zip reader runs first. libudfread provides a fallback. Windows IMAPI fixtures cover 1.02, 1.50, 2.00, 2.01 and 2.50. Version 2.60 has synthetic coverage. Partition layout affects results.

**El Torito**

Look in [BOOT] for BIOS and EFI images from the first boot catalog block. Size comes from the count of 512-byte load sectors or floppy geometry. A boot entry may expose only the beginning of a file.

**NRG**

Nero Burning ROM data tracks described by ETNF, ETN2, DAOI and DAOX tables. No manual session selection or CD Audio extraction.

**CUE + BIN · MDS + MDF**

Open the CDRWIN CUE beside its BIN. The reader selects the first data track with INDEX 01. Alcohol 120% MDS requires a matching MDF with the same base name. Geometry comes from the MDF, which can also open directly.

**RAW CD**

Reads 2,048-byte sectors, 2,336-byte sectors at offset 0 or 8, and 2,352 or 2,448-byte sectors at offset 16 or 24. Detects a 150-sector pregap. Mode 2 Form 2 is unsupported.

**ISZ · CSO**

Single-file UltraISO ISZ with three-byte table entries and zero, stored, zlib or bzip2 blocks. CSO v1 accepts 2,048-byte blocks, stored or raw Deflate. Excludes split and password-protected images, CSO v2, ZSO and DAA.

Disk images & volumes
------------------------

**IMG · ext3 · ext4**

Reads a filesystem image or the first suitable MBR/GPT partition. Supports direct and indirect blocks, extents and sparse files. Check etc/os-release with F3. Use a cleanly unmounted image. Journal replay, encryption and inline data are unavailable. Symlinks are skipped.

**IMG · TAR · gzip**

Update images with USTAR or GNU TAR, optionally wrapped in gzip, expose partition files and .files trees for ext3/ext4. Direct gzip-compressed ext images also work. Each decoded gzip stream occupies up to 256 MiB in memory. TAR links are skipped.

**DMG · Apple UDIF**

Single-volume XML blkx images with on-demand reads of zero, raw, zlib and bzip2 blocks. Opens the first accessible HFS+ or HFSX volume. Reads file data forks across up to eight extents. Omits resource forks, extended attributes and links. APFS inside DMG yields disk.img only. No encryption, LZFSE, ADC or binary plist.

**FAT · NTFS**

Standalone volumes via the embedded 7-Zip reader. FAT detection considers .fat and .img with a boot jump (EB or E9). NTFS is identified by its OEM string at byte 3. A partitioned disk may need to be split into volumes first.

**HFS+ · HFSX · APFS**

Standalone unencrypted .hfs, .hfsx and .apfs volumes. In raw IMG files the reader looks for H+ or HX at byte 1,024 or the APFS container marker NXSB at byte 32. This path is separate from DMG decoding.

**VHD · VHDX**

Extract the logical disk with F5. VHD detection uses a conectix header or footer in the last 512 bytes. VHDX starts with vhdxfile. Reserve the full logical disk size. Parent disks are not attached automatically.

**VDI · VMDK · QCOW · QCOW2**

Standalone disks via 7-Zip. Detection uses .vdi and 0xBEDA107F at byte 64, KDMV for VMDK and QFI FB for QCOW. Extract the IMG before opening partitions. Missing segments and backing files are not resolved automatically.

Mail & documents
-------------------

**EML · MIME · MHT · MHTML**

View headers.txt, plain text, HTML and attachments separately. Handles nested multipart sections through depth 24, Base64 and quoted-printable. The MIME reader accepts files up to 128 MiB and headers up to 256 KiB per part.

**MBox · The Bat! TBB**

Splits mailboxes into message-000001.eml and subsequent messages. MBox boundaries use lines beginning with “From ” including the space. TBB uses 48-byte record headers. Extract an EML and reopen it to browse attachments.

**Outlook PST**

ANSI 14/15 and Unicode 23 with no encoding or permutative encoding. Record IDs name folders. Available fields include subject, sender, recipients, headers, plain text, HTML, compressed RTF, binary properties and simple attachments (filename.txt and attachment.bin). Only the first Heap-on-Node page is read for properties. Messages may be missing. Excludes High encoding, 4 KiB pages and OST.

**PDF**

Embedded files only, up to 128 MiB per document. Follows /EF references including annotations and descriptions in ObjStm. Reads raw and FlateDecode streams and UTF-16BE or UTF-8 names. Removes paths, resolves name collisions and deduplicates streams. Older revisions may surface. Excludes encrypted files, external references, pages, images and other filters. Scripts never run. A PDF without readable attachments will not open.

Game archives
----------------

**MPQ · W3M · W3X**

Blizzard archives and Warcraft III maps through StormLib. For wrapped maps the reader looks for MPQ at 512-byte intervals within the first 64 KiB. Without a complete listfile some entries have generated names.

**FreeSpace VP**

VPVP through version 2. Reads 44-byte index records. Zero-length directory markers reconstruct the folder hierarchy, including empty directories.

**Valve VPK**

Versions 1 and 2, directory tree up to 64 MiB. Open the file ending in _dir.vpk and keep the numbered _000.vpk, _001.vpk and subsequent volumes alongside it.

**PAK · PACK**

Requires the PACK signature. Each 64-byte directory record contains a 56-byte name field, offset and size. Other formats using the .pak extension are outside this reader.

**WAD2 · WAD3**

Exports uncompressed resources as .lmp files. Uses 32-byte directory entries with a 16-byte name field. A compressed entry can prevent the archive from opening.

**BSP · VBSP**

GoldSrc BSP version 30 has 15 lump slots. Source VBSP has 64. Nonempty sections appear as numbered binary files. Source lump 40 is exposed as pakfile.zip.

**Steam GCF**

Cache versions 5 and 6. Reads local, unencrypted blocks. Missing content cannot be downloaded by the plugin. The block table is capped at 16 million blocks.

**Xbox XZP**

Version 6 with piZx signature and a 36-byte header. The reader uses CRC values as identifiers when names are missing.

**Relic SGA · BIG**

SGA 2.0, 4.0, 5.0, 6.0 and 7.0. Supports stored and zlib data. Homeworld 2 BIG requires the _ARCHIVE signature. The original Homeworld RBF1.23 layout is unsupported.

**Egosoft CAT + DAT**

Open a plain-text CAT listing names and sizes. The corresponding DAT must share the base name and directory. Encoded X2/X3 catalogs and PCK are unsupported.

Archives & debug data
------------------------

**Microsoft PDB**

Microsoft C/C++ MSF 7.00 only. The Streams folder preserves stream numbers. Page sizes must be powers of two from 512 to 65,536 bytes. The stream directory is limited to 64 MiB. No DIA symbol resolution.

**LZH · LHA**

The embedded 7-Zip Lzh handler lists and extracts entries from .lzh and .lha archives. Large-file probing checks for the -lh method prefix at offset 2.

**HA**

Read-only HA archives use the embedded WCX-HA decoder. Stored data and methods 1 and 2 are decoded after validating bounded member ranges and CRC32.

**XZ**

XZ streams are decoded with the 7-Zip C decoder, including concatenated streams and CRC checks. A plain XZ stream is shown as one extracted file.

**TAR.XZ**

An XZ stream containing TAR is indexed read-only. USTAR, GNU TAR and PAX path and size records are handled. Links and special device records are skipped.

Reader limits
----------------

**WCX**

Unicode and ANSI interfaces with 64-bit sizes, background extraction, progress and cancellation. Ctrl+PgDn uses content probing. Some handlers also check the extension. The initial probe sets a 32 MiB read budget and a 2.5-second deadline. Full opening can still reject an incomplete file.

**IMG · ISO · UDF**

Image trees allow up to 96 levels, 500,000 entries, 1,000,000 extents and 1,023 characters per WCX path. Decoded parts in memory are limited to 256 MiB per open container. Invalid Windows names can be skipped. Case-insensitive collisions can add a numeric suffix.

**F5**

Extraction writes a temporary file beside the destination, then replaces the target after success. Cancellation or failure removes the temporary file. The Test command reads selected data without authenticating publishers or checking every nested archive and disk checksum.

Acknowledgements
-------------------

Thank you to the authors, maintainers and contributors whose code, documentation and test files helped us build WCX-Observer.

Original plugin and platform
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

`DEB for Total Commander <https://github.com/nr084/wcx-observer/blob/main/NOTICE.txt>`_

Alexandre Maximov (2002) and Konstantin Vlasov (2012) wrote the original DEB plugin. Its reader is still part of WCX-Observer.

`Total Commander <https://www.ghisler.com/>`_

Christian Ghisler and Ghisler Software created Total Commander and the WCX interface. We used the WCX 2.21 SE reference to integrate browsing, search and extraction.

`Windows <https://learn.microsoft.com/windows/>`_

Microsoft provides the Windows Installer and Cabinet APIs, the MSIX and PST specifications, and IMAPI for our optical disc tests.

Libraries in the plugin
~~~~~~~~~~~~~~~~~~~~~~~~~~

`StormLib <https://github.com/ladislav-zezula/StormLib>`_

Ladislav Zezula and contributors made it possible to list and extract Blizzard MPQ archives. We use the copy distributed with Observer.

`7-Zip 26.06 & LZMA SDK <https://github.com/ip7z/7zip/releases/tag/26.06>`_

Igor Pavlov and the 7-Zip contributors wrote the LZMA and LZMA2 decoders and the handlers we use for NSIS, UDF, LZH, virtual disks and filesystems. The LZFSE decoder in 7-Zip draws on work by Apple.

`zlib & blast <https://github.com/madler/zlib>`_

Jean-loup Gailly and Mark Adler created zlib for Deflate, gzip and zlib streams. Mark Adler also wrote blast, which we use to decompress PKWARE DCL data in installers.

`bzip2 <https://sourceware.org/bzip2/>`_

Julian R. Seward and the bzip2 contributors wrote libbzip2, which decodes compressed blocks in ISZ and DMG images.

`libudfread <https://code.videolan.org/videolan/libudfread>`_

Petri Hintukainen, the VLC authors and VideoLAN provide a second way to read UDF directory trees when the first reader cannot open a disc.

Format research and documentation
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

`Observer for FAR <https://github.com/lazyhamster/Observer>`_

Ariman and the Observer contributors published the modules we consulted to understand installer layouts, game archives and the range of supported containers.

`TotalObserver <https://totalcmd.net/plugins/totalobserver>`_

Egor Vlaznev brought Observer modules to Total Commander. We studied the plugin interface and module configuration in version 1.2.0.

**HLLib & Egosoft**

Ryan Gregg’s HLLib helped us interpret Valve archive structures. Egosoft documented the relationship between CAT catalogs and DAT files.

**Linux, OSDev & Apple**

Linux kernel contributors documented ext4 and the ISO and High Sierra structures. The OSDev community explained El Torito boot catalogs. Apple published the HFS Plus volume specification.

**RPM, libarchive & Linux packages**

The RPM and libarchive teams documented RPM tags and CPIO. We consulted work by the AppImage, Flatpak, OSTree, Alpine apk-tools and Snap teams, as well as documentation from Arch Linux, Void Linux and Gentoo.

`PDF Association & Mozilla PDF.js <https://pdfa.org/files-inside-pdf/>`_

The PDF Association explained how PDFs reference embedded files. The Mozilla PDF.js contributors published sample documents we used to check attachments and annotations.

Development and testing
~~~~~~~~~~~~~~~~~~~~~~~~~~

`LLVM-MinGW <https://github.com/mstorsjo/llvm-mingw>`_

Martin Storsjö and the LLVM-MinGW, LLVM, Clang and MinGW-w64 communities provide the tools behind both Windows editions of the plugin.

`WCX-HA <https://github.com/nr084/WCX-HA>`_

The WCX-HA sources provide the read-only HA decoder embedded in this release.

`LLVM-MinGW XP <https://github.com/mon/llvm-mingw-xp>`_

The separate 32-bit XP edition uses the MSVCRT toolchain maintained by mon and the LLVM-MinGW XP contributors.

`pycdlib <https://github.com/clalancette/pycdlib>`_

Chris Lalancette and the pycdlib contributors made it possible to generate the UDF 2.60 image used in our tests.

© 2026 nr084 · `GPL-2.0-or-later <https://github.com/nr084/wcx-observer/blob/main/NOTICE.txt>`_
