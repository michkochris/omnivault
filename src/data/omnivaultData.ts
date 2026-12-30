export type AppletCategory =
  | 'System & PID 1 Init'
  | 'Process, Storage & Kernel'
  | 'Filesystem & Data'
  | 'Pattern & Stream'
  | 'Viewers & TUI'
  | 'Network Stack'
  | 'Codecs & Digests'
  | 'Rescue Shells';

export type EngineTier = 'Tier 1 · C89 Metal' | 'Layer 0 · arch-utils' | 'Tier 3 · C++20 FFI';

export interface AppletSpec {
  name: string;
  handler: string;
  moduleFile: string;
  tier: EngineTier;
  category: AppletCategory;
  argType: 'NONE' | 'PATH' | 'DIR' | 'SERVICE';
  flags: string[];
  summary: string;
  example: string;
}

/**
 * Strictly alphabetical .rodata applet registry mirrored from omnivault/omni_core.c
 * (55 registered utilities).
 */
export const OMNI_APPLETS: AppletSpec[] = [
  { name: 'ar', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_nullmatter.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['d', 'p', 'q', 'r', 't', 'x', '-d', '-p', '-q', '-r', '-t', '-x'], summary: 'Create, inspect, and extract UNIX static archives and .deb containers.', example: 'ar -t libarchutils.a' },
  { name: 'cat', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-A', '-n', '-u', '-v'], summary: 'Concatenate files and stream contents to standard output.', example: 'cat -n README.md' },
  { name: 'chmod', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_nullmatter.c', tier: 'Layer 0 · arch-utils', category: 'Filesystem & Data', argType: 'PATH', flags: ['-R', '-v'], summary: 'Modify POSIX permission bits on files and directories.', example: 'chmod 755 _install/bin/omnivault' },
  { name: 'chown', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_nullmatter.c', tier: 'Layer 0 · arch-utils', category: 'Filesystem & Data', argType: 'PATH', flags: ['-R', '-v'], summary: 'Change user and group ownership of filesystem paths.', example: 'chown -R root:root /mnt/sysroot' },
  { name: 'cp', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-a', '-f', '-i', '-p', '-r', '-v'], summary: 'Copy files and directory trees with metadata preservation.', example: 'cp -a omnivault.h _install/include/' },
  { name: 'dd', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: [], summary: 'Block-level raw byte copying and conversion primitive.', example: 'dd if=/dev/zero of=disk.img bs=4096 count=16' },
  { name: 'echctl', handler: 'omni_titan_main', moduleFile: 'omnivault/omni_titan.cc', tier: 'Tier 3 · C++20 FFI', category: 'System & PID 1 Init', argType: 'SERVICE', flags: ['blame', 'hud', 'list', 'pulse', 'reload', 'restart', 'start', 'status', 'stop', 'tree'], summary: 'Control client for the Echelon Titan supervisor over OMNI-SPEECH AF_UNIX.', example: 'echctl list' },
  { name: 'echelond', handler: 'dispatch_echelond', moduleFile: 'omnivault/omni_titan.cc', tier: 'Tier 3 · C++20 FFI', category: 'System & PID 1 Init', argType: 'NONE', flags: ['--recover'], summary: 'Upper Echelon C++20 DAG service supervision daemon.', example: 'echelond --recover' },
  { name: 'egrep', handler: 'omni_quasar_main', moduleFile: 'omnivault/omni_quasar.cc', tier: 'Tier 3 · C++20 FFI', category: 'Pattern & Stream', argType: 'PATH', flags: ['-E', '-F', '-c', '-i', '-l', '-n', '-q', '-r', '-v'], summary: 'Extended regular expression search backed by SIMD & Pike VM.', example: 'egrep -n "OMNI_API" omnivault/omni_core.c' },
  { name: 'fgrep', handler: 'omni_quasar_main', moduleFile: 'omnivault/omni_quasar.cc', tier: 'Tier 3 · C++20 FFI', category: 'Pattern & Stream', argType: 'PATH', flags: ['-E', '-F', '-c', '-i', '-l', '-n', '-q', '-r', '-v'], summary: 'Fixed-string literal search without regex metacharacter overhead.', example: 'fgrep -n "GPLv3" README.md' },
  { name: 'grep', handler: 'omni_quasar_main', moduleFile: 'omnivault/omni_quasar.cc', tier: 'Tier 3 · C++20 FFI', category: 'Pattern & Stream', argType: 'PATH', flags: ['-E', '-F', '-c', '-i', '-l', '-n', '-q', '-r', '-v'], summary: 'High-throughput pattern matcher over files and standard streams.', example: 'grep -n "Solarus" README.md' },
  { name: 'gunzip', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_deflate.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-1', '-9', '-c', '-d', '-f', '-k', '-v'], summary: 'Clean-room RFC 1952 DEFLATE decompression without external zlib.', example: 'gunzip -k archive.tar.gz' },
  { name: 'gzip', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_deflate.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-1', '-9', '-c', '-d', '-f', '-k', '-v'], summary: 'Clean-room gzip/DEFLATE compressor implemented in ANSI C89.', example: 'gzip -9 -k initramfs.cpio' },
  { name: 'halt', handler: 'omni_solaris_main', moduleFile: 'omnivault/omni_solaris.c', tier: 'Tier 1 · C89 Metal', category: 'System & PID 1 Init', argType: 'NONE', flags: ['-f', '-n', '-w'], summary: 'Signal Solarus PID 1 to sync filesystems and halt the host.', example: 'halt -w' },
  { name: 'httpd', handler: 'omni_ion_main', moduleFile: 'omnivault/omni_ion.cc', tier: 'Tier 3 · C++20 FFI', category: 'Network Stack', argType: 'NONE', flags: ['--once', '-f', '-h', '-p', '-v'], summary: 'Lightweight embedded HTTP server backed by Layer 0 HTTP FSM.', example: 'httpd -f -p 8080 -h /srv/www' },
  { name: 'init', handler: 'omni_solaris_main', moduleFile: 'omnivault/omni_solaris.c', tier: 'Tier 1 · C89 Metal', category: 'System & PID 1 Init', argType: 'NONE', flags: [], summary: 'Zero-heap ANSI C89 PID 1 init floor with fault recovery ladder.', example: 'init' },
  { name: 'insmod', handler: 'omni_vanguard_main', moduleFile: 'omnivault/omni_vanguard.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'PATH', flags: [], summary: 'Load Linux kernel module (.ko) via direct finit_module syscall.', example: 'insmod virtio_blk.ko' },
  { name: 'kill', handler: 'omni_vector_main', moduleFile: 'omnivault/omni_vector.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'NONE', flags: ['-15', '-9', '-l', '-s'], summary: 'Dispatch POSIX signals to processes and process groups.', example: 'kill -l' },
  { name: 'less', handler: 'omni_horizon_main', moduleFile: 'omnivault/omni_horizon.cc', tier: 'Tier 3 · C++20 FFI', category: 'Viewers & TUI', argType: 'PATH', flags: [], summary: 'Interactive bidirectional file pager with search navigation.', example: 'less docs/ABI.md' },
  { name: 'linuxrc', handler: 'omni_solaris_main', moduleFile: 'omnivault/omni_solaris.c', tier: 'Tier 1 · C89 Metal', category: 'System & PID 1 Init', argType: 'NONE', flags: [], summary: 'Initrd/initramfs early-userspace entry alias for Solarus PID 1.', example: 'linuxrc' },
  { name: 'ln', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_nullmatter.c', tier: 'Layer 0 · arch-utils', category: 'Filesystem & Data', argType: 'PATH', flags: [], summary: 'Create hard and symbolic filesystem links.', example: 'ln -s /usr/bin/omnivault /bin/sh' },
  { name: 'ls', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-1', '-A', '-F', '-L', '-R', '-a', '-h', '-l', '-r', '-t'], summary: 'List directory contents with permissions, sizes, and sorting.', example: 'ls -lh omnivault' },
  { name: 'md5sum', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_md5sums.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: [], summary: 'Compute and verify RFC 1321 MD5 message digests.', example: 'md5sum README.md' },
  { name: 'mkdir', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'DIR', flags: ['-m', '-p'], summary: 'Create directories including nested parent paths.', example: 'mkdir -p /mnt/sysroot/usr/bin' },
  { name: 'modprobe', handler: 'omni_vanguard_main', moduleFile: 'omnivault/omni_vanguard.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'NONE', flags: ['-S', '-d', '-f', '-n', '-q', '-r', '-v'], summary: 'Resolve module dependency graphs and load/unload kernel drivers.', example: 'modprobe -v overlay' },
  { name: 'more', handler: 'omni_horizon_main', moduleFile: 'omnivault/omni_horizon.cc', tier: 'Tier 3 · C++20 FFI', category: 'Viewers & TUI', argType: 'PATH', flags: [], summary: 'Forward stream pager for minimal terminal rescue sessions.', example: 'more LICENSE' },
  { name: 'mount', handler: 'omni_orbit_main', moduleFile: 'omnivault/omni_orbit.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'PATH', flags: ['--bind', '--rbind', '-a', '-o', '-r', '-t', '-v', '-w'], summary: 'Attach block devices, procfs, sysfs, devtmpfs, and bind mounts.', example: 'mount -t proc proc /proc' },
  { name: 'mv', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-f', '-i', '-v'], summary: 'Atomically rename or relocate files across mount boundaries.', example: 'mv stage.bin omnivault' },
  { name: 'nice', handler: 'omni_vector_main', moduleFile: 'omnivault/omni_vector.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'NONE', flags: [], summary: 'Execute a utility with adjusted Linux scheduling priority.', example: 'nice -n 10 make all' },
  { name: 'omniash', handler: 'omni_nebula_main', moduleFile: 'omnivault/omni_nebula.cc', tier: 'Tier 3 · C++20 FFI', category: 'Rescue Shells', argType: 'PATH', flags: [], summary: 'Strictly POSIX-compliant powerhouse shell built on Layer 0 lexer/expr.', example: 'omniash -c "echo ready"' },
  { name: 'ping', handler: 'omni_ion_main', moduleFile: 'omnivault/omni_ion.cc', tier: 'Tier 3 · C++20 FFI', category: 'Network Stack', argType: 'NONE', flags: ['-W', '-c', '-i', '-p', '-q', '-s'], summary: 'ICMP echo reachability and round-trip latency probe.', example: 'ping -c 3 127.0.0.1' },
  { name: 'poweroff', handler: 'omni_solaris_main', moduleFile: 'omnivault/omni_solaris.c', tier: 'Tier 1 · C89 Metal', category: 'System & PID 1 Init', argType: 'NONE', flags: ['-f', '-n', '-w'], summary: 'Orderly shutdown and ACPI power-off sequence through Solarus.', example: 'poweroff -w' },
  { name: 'readlink', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_nullmatter.c', tier: 'Layer 0 · arch-utils', category: 'Filesystem & Data', argType: 'PATH', flags: [], summary: 'Resolve symbolic links and canonical filesystem paths.', example: 'readlink -f /bin/sh' },
  { name: 'reboot', handler: 'omni_solaris_main', moduleFile: 'omnivault/omni_solaris.c', tier: 'Tier 1 · C89 Metal', category: 'System & PID 1 Init', argType: 'NONE', flags: ['-f', '-n'], summary: 'Flush state, terminate supervisors, and restart kernel.', example: 'reboot' },
  { name: 'rm', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-f', '-i', '-r', '-rf', '-v'], summary: 'Unlink files and recursively prune directory subtrees.', example: 'rm -rf _build_stage' },
  { name: 'rmmod', handler: 'omni_vanguard_main', moduleFile: 'omnivault/omni_vanguard.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'NONE', flags: [], summary: 'Unload a live kernel module from the running kernel.', example: 'rmmod dummy_mod' },
  { name: 'sanitize', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: [], summary: 'Path-jail & canonicalization verifier backed by utility_defensive.', example: 'sanitize /mnt/sysroot/../etc/passwd' },
  { name: 'sed', handler: 'omni_quasar_main', moduleFile: 'omnivault/omni_quasar.cc', tier: 'Tier 3 · C++20 FFI', category: 'Pattern & Stream', argType: 'PATH', flags: ['-E', '-e', '-f', '-i', '-n', '-r'], summary: 'Non-interactive stream editor supporting POSIX & extended regex.', example: 'sed -E "s/BusyBox/Omnivault/g" README.md' },
  { name: 'service', handler: 'omni_titan_main', moduleFile: 'omnivault/omni_titan.cc', tier: 'Tier 3 · C++20 FFI', category: 'System & PID 1 Init', argType: 'SERVICE', flags: ['blame', 'hud', 'list', 'pulse', 'reload', 'restart', 'start', 'status', 'stop', 'tree'], summary: 'Manage Echelon supervised services, dependency trees, and boot blame.', example: 'service tree' },
  { name: 'sh', handler: 'omni_nebula_main', moduleFile: 'omnivault/omni_nebula.cc', tier: 'Tier 3 · C++20 FFI', category: 'Rescue Shells', argType: 'PATH', flags: [], summary: 'POSIX /bin/sh entry alias routed directly into omniash.', example: 'sh -c "uname -a"' },
  { name: 'sha256sum', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_digestion.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: [], summary: 'Compute FIPS 180-4 SHA-256 digests for packages and artifacts.', example: 'sha256sum docs/ABI.md' },
  { name: 'tar', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_rawmatter.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['c', 't', 'x', '-C', '-J', '-c', '-f', '-t', '-v', '-x', '-z'], summary: 'Streaming POSIX ustar/PAX archiver with integrated gzip/xz/zstd.', example: 'tar -tvf rootfs.tar.zst' },
  { name: 'tictactoe', handler: 'omni_tui_main', moduleFile: 'omnivault/omni_tui.cc', tier: 'Tier 3 · C++20 FFI', category: 'Viewers & TUI', argType: 'NONE', flags: [], summary: 'Interactive terminal UI benchmark applet exercising PTY input/render.', example: 'tictactoe' },
  { name: 'touch', handler: 'omni_matrix_main', moduleFile: 'omnivault/omni_matrix.c', tier: 'Tier 1 · C89 Metal', category: 'Filesystem & Data', argType: 'PATH', flags: ['-a', '-c', '-m', '-t'], summary: 'Create empty files or update access/modification timestamps.', example: 'touch .compile.stamp' },
  { name: 'tui', handler: 'omni_tui_main', moduleFile: 'omnivault/omni_tui.cc', tier: 'Tier 3 · C++20 FFI', category: 'Viewers & TUI', argType: 'NONE', flags: [], summary: 'Full-screen Omnivault terminal control dashboard.', example: 'tui' },
  { name: 'umount', handler: 'omni_orbit_main', moduleFile: 'omnivault/omni_orbit.c', tier: 'Tier 1 · C89 Metal', category: 'Process, Storage & Kernel', argType: 'PATH', flags: ['-a', '-f', '-l', '-r', '-v'], summary: 'Detach mounted filesystems with lazy or read-only fallback.', example: 'umount -l /mnt/sysroot' },
  { name: 'unxz', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_xz.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-0', '-1', '-9', '-c', '-d', '-f', '-k', '-q', '-t', '-v', '-z', '--compress', '--decompress', '--force', '--keep', '--list', '--test', '--verbose'], summary: 'Clean-room LZMA2/XZ stream decoder with zero liblzma dependency.', example: 'unxz -k linux.tar.xz' },
  { name: 'unzstd', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_zstd.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-c', '-d', '-f', '-k', '-q', '-v', '-z'], summary: 'Clean-room RFC 8878 Zstandard decompressor in strict ANSI C89.', example: 'unzstd -k core.pkg.tar.zst' },
  { name: 'vi', handler: 'omni_horizon_main', moduleFile: 'omnivault/omni_horizon.cc', tier: 'Tier 3 · C++20 FFI', category: 'Viewers & TUI', argType: 'PATH', flags: [], summary: 'Modal terminal text editor built for rescue and CLFS environments.', example: 'vi /etc/arch-utils/arch-utils-config' },
  { name: 'wget', handler: 'omni_ion_main', moduleFile: 'omnivault/omni_ion.cc', tier: 'Tier 3 · C++20 FFI', category: 'Network Stack', argType: 'NONE', flags: ['--http2', '--spider', '-O', '-P', '-S', '-c', '-q'], summary: 'HTTP/1.1-2-3 + Hybrid TLS 1.3 (X25519MLKEM768) downloader.', example: 'wget --http2 -S https://mirror.archlinux.org/' },
  { name: 'xz', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_xz.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-0', '-1', '-9', '-c', '-d', '-f', '-k', '-q', '-t', '-v', '-z', '--compress', '--decompress', '--force', '--keep', '--list', '--test', '--verbose'], summary: 'Clean-room LZMA2/XZ compressor and integrity verifier.', example: 'xz -t package.tar.xz' },
  { name: 'xzcat', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_xz.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-0', '-1', '-9', '-c', '-d', '-f', '-k', '-q', '-t', '-v', '-z', '--compress', '--decompress', '--force', '--keep', '--list', '--test', '--verbose'], summary: 'Decompress XZ streams directly to standard output.', example: 'xzcat data.tar.xz' },
  { name: 'zcat', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_deflate.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-1', '-9', '-c', '-d', '-f', '-k', '-v'], summary: 'Decompress gzip streams directly to standard output.', example: 'zcat Packages.gz' },
  { name: 'zstd', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_zstd.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-c', '-d', '-f', '-k', '-q', '-v', '-z'], summary: 'Clean-room RFC 8878 Zstandard codec verified against host zstd -1/-3/-19.', example: 'zstd -dc core.pkg.tar.zst' },
  { name: 'zstdcat', handler: 'dispatch_nullmatter', moduleFile: 'omnivault/utility_zstd.c', tier: 'Layer 0 · arch-utils', category: 'Codecs & Digests', argType: 'PATH', flags: ['-c', '-d', '-f', '-k', '-q', '-v', '-z'], summary: 'Decompress Zstandard payloads directly to stdout.', example: 'zstdcat core.db.tar.zst' },
];

export interface ArchitectureLayer {
  id: string;
  layerNumber: string;
  name: string;
  subtitle: string;
  standard: string;
  keyModules: string[];
  exportTarget: string;
  description: string;
}

export const ARCHITECTURE_LAYERS: ArchitectureLayer[] = [
  {
    id: 'layer-0',
    layerNumber: 'Layer 0',
    name: 'arch-utils',
    subtitle: 'Bare-Metal Rescue Bedrock & Gen 2 Substrate',
    standard: 'Strict ANSI C89 · Zero External Libs',
    keyModules: [
      'utility_slice.c',
      'utility_arena.c',
      'utility_lexer.c',
      'utility_expr.c',
      'utility_regex.c',
      'utility_diff.c',
      'utility_zstd.c',
      'utility_mlkem768.c',
      'utility_tls13_hybrid.c',
    ],
    exportTarget: 'export_>_arch-utils.sh → libarchutils.a',
    description:
      'Zero-copy slices, O(1) arenas with string interning, 7-mode pull lexer, Pratt expression evaluator, ReDoS-proof Pike regex VM, bounded Myers diff, clean-room zstd/xz/deflate/cpio codecs, and FIPS 202/203 PQC hybrid TLS 1.3.',
  },
  {
    id: 'layer-1',
    layerNumber: 'Layer 1',
    name: 'omnivault',
    subtitle: 'Multi-Call Applet Engine & Stateful Floor',
    standard: 'Pure C89 Core · Clang ThinLTO & GCC LTO',
    keyModules: [
      'omni_core.c',
      'omni_cli.c',
      'omni_matrix.c',
      'omni_orbit.c',
      'omni_vanguard.c',
      'omni_vector.c',
      'omni_ipc.c',
      'omni_beacon.c',
    ],
    exportTarget: '_install/bin/omnivault · _install/lib/libomnivault.so',
    description:
      'Binary-searched .rodata registry of 55 full-featured utilities, zero-heap :: and ++ command chain slicer, direct Linux syscall wrappers, and directional export pipelines that keep all five repositories synchronized.',
  },
  {
    id: 'layer-2',
    layerNumber: 'Layer 2',
    name: 'Linux Package Trifecta',
    subtitle: 'Debian · Fedora/RHEL · Arch Linux VTables',
    standard: 'Unified utility_tri_repo_ops_t ABI',
    keyModules: [
      'utility_tri_pkg.c',
      'utility_tri_pkg_deb.c',
      'utility_tri_pkg_rpm.c',
      'utility_tri_pkg_alpm.c',
      'runepkg_cli.c',
      'util_dvf_rpm.c',
      'pacfiend_cli.c',
      'crackpkg_pack.c',
    ],
    exportTarget: 'runepkg (.deb) · util_dvf (.rpm) · pacfiend (.pkg.tar.zst)',
    description:
      'Independent distro package managers and source builders sharing Layer 0 codecs, path jailing, and zero-copy mmap package databases under /srv/lib without pulling in libapt, librpm, or libalpm.',
  },
  {
    id: 'layer-3',
    layerNumber: 'Layer 3',
    name: 'C++20 FFI Performance Engines',
    subtitle: 'Flat extern "C" ABI Bridge (omni_bridge.h)',
    standard: 'C++20 (-fno-exceptions -fno-rtti)',
    keyModules: [
      'omni_nebula.cc',
      'omni_quasar.cc',
      'omni_horizon.cc',
      'omni_ion.cc',
      'omni_index.cc',
      'omni_tui.cc',
      'omni_guard.cc',
    ],
    exportTarget: 'omniash · SIMD grep · Patricia Trie · vi · httpd',
    description:
      'High-level engines woven into the C89 floor via opaque handles and flat C linkage: the omniash POSIX shell, SIMD pattern matching, Patricia Trie completion index, terminal UI, and FFI memory guards.',
  },
  {
    id: 'layer-4',
    layerNumber: 'Layer 4',
    name: 'Echelon /INIT',
    subtitle: 'Solarus PID 1 Floor + Titan DAG Supervisor',
    standard: 'Zero-Heap C89 PID 1 + C++20 Supervisor',
    keyModules: [
      'omni_solaris.c',
      'omni_titan.cc',
      'echelon_main.c',
      'omni_spawn.c',
      'omni_event_loop.c',
      'omni_echelon_shm.h',
      'omni_speech.h',
    ],
    exportTarget: 'export_>_echelon.sh → _install/sbin/echelon',
    description:
      'Two-tier self-healing Linux init architecture. Solarus handles early mounts, SIGCHLD reaping, and fault recovery ladders with zero malloc(), while Titan orchestrates service dependency DAGs over OMNI-SPEECH IPC and A/B shared memory.',
  },
];

export type ServiceState = 'ACTIVE' | 'STARTING' | 'STOPPED' | 'DEGRADED' | 'FAILED' | 'RECOVERING';

export interface EchelonService {
  id: string;
  name: string;
  tier: 'Solarus C89' | 'Titan C++20';
  pid: number | null;
  state: ServiceState;
  bootMs: number;
  restarts: number;
  deps: string[];
  critical: boolean;
  description: string;
  shmSlot: 'A' | 'B';
}

export const INITIAL_ECHELON_SERVICES: EchelonService[] = [
  {
    id: 'solaris-pid1',
    name: 'solaris-pid1',
    tier: 'Solarus C89',
    pid: 1,
    state: 'ACTIVE',
    bootMs: 4,
    restarts: 0,
    deps: [],
    critical: true,
    description: 'Zero-heap PID 1 kernel floor, SIGCHLD reaper, and A/B SHM watchdog.',
    shmSlot: 'A',
  },
  {
    id: 'early-mounts',
    name: 'early-mounts',
    tier: 'Solarus C89',
    pid: 14,
    state: 'ACTIVE',
    bootMs: 11,
    restarts: 0,
    deps: ['solaris-pid1'],
    critical: true,
    description: 'Mounts /proc, /sys, /dev (devtmpfs), and /run via omni_orbit.',
    shmSlot: 'A',
  },
  {
    id: 'omni-speech-ipc',
    name: 'omni-speech-ipc',
    tier: 'Solarus C89',
    pid: 28,
    state: 'ACTIVE',
    bootMs: 9,
    restarts: 0,
    deps: ['early-mounts'],
    critical: true,
    description: 'AF_UNIX control socket broker linking Solarus, Titan, and echctl.',
    shmSlot: 'A',
  },
  {
    id: 'titan-supervisor',
    name: 'echelond-titan',
    tier: 'Titan C++20',
    pid: 42,
    state: 'ACTIVE',
    bootMs: 18,
    restarts: 0,
    deps: ['omni-speech-ipc'],
    critical: true,
    description: 'Upper Echelon C++20 DAG scheduler with deterministic fault recovery.',
    shmSlot: 'A',
  },
  {
    id: 'net-beacon',
    name: 'net-beacon',
    tier: 'Titan C++20',
    pid: 108,
    state: 'ACTIVE',
    bootMs: 34,
    restarts: 0,
    deps: ['titan-supervisor'],
    critical: false,
    description: 'Layer 0 HTTP/1.1-2-3 & Hybrid PQC TLS 1.3 network transport unit.',
    shmSlot: 'A',
  },
  {
    id: 'pkg-trifecta-db',
    name: 'pkg-trifecta-db',
    tier: 'Titan C++20',
    pid: 119,
    state: 'ACTIVE',
    bootMs: 22,
    restarts: 0,
    deps: ['early-mounts', 'titan-supervisor'],
    critical: false,
    description: 'Read-only mmap index daemon for runepkg, util_dvf, and pacfiend.',
    shmSlot: 'A',
  },
  {
    id: 'httpd-edge',
    name: 'httpd-edge',
    tier: 'Titan C++20',
    pid: 147,
    state: 'ACTIVE',
    bootMs: 29,
    restarts: 0,
    deps: ['net-beacon'],
    critical: false,
    description: 'Embedded omni_ion HTTP service exposing static assets and health probes.',
    shmSlot: 'A',
  },
  {
    id: 'omniash-tty1',
    name: 'omniash-tty1',
    tier: 'Titan C++20',
    pid: 164,
    state: 'ACTIVE',
    bootMs: 15,
    restarts: 0,
    deps: ['titan-supervisor', 'pkg-trifecta-db'],
    critical: false,
    description: 'Interactive POSIX rescue & login shell bound to /dev/tty1.',
    shmSlot: 'A',
  },
];

export interface SimulatedPackage {
  name: string;
  version: string;
  distro: 'debian' | 'fedora' | 'arch';
  format: string;
  arch: string;
  sizeKb: number;
  installed: boolean;
  summary: string;
}

export const INITIAL_PACKAGES: SimulatedPackage[] = [
  { name: 'arch-utils-core', version: '2.4.0-1', distro: 'arch', format: '.pkg.tar.zst', arch: 'x86_64', sizeKb: 412, installed: true, summary: 'Layer 0 pure C89 bare-metal utilities and codecs' },
  { name: 'echelon-init', version: '1.0.0-3', distro: 'arch', format: '.pkg.tar.zst', arch: 'x86_64', sizeKb: 288, installed: true, summary: 'Solarus PID 1 and Titan DAG service supervisor' },
  { name: 'musl-toolchain-sysroot', version: '1.2.5-2', distro: 'debian', format: '.deb', arch: 'amd64', sizeKb: 1840, installed: true, summary: 'Static musl C library headers and runtime crt objects' },
  { name: 'runepkg-base', version: '1.4.2-1', distro: 'debian', format: '.deb', arch: 'amd64', sizeKb: 310, installed: true, summary: 'Debian binary package manager and runas source forge' },
  { name: 'util-dvf-rpm6', version: '6.0.1-1.fc42', distro: 'fedora', format: '.rpm', arch: 'x86_64', sizeKb: 364, installed: true, summary: 'Hardened RPM v6 parser, CPIO extractor, and builder' },
  { name: 'llvm-thinlto-runtime', version: '19.1.7-1.fc42', distro: 'fedora', format: '.rpm', arch: 'x86_64', sizeKb: 4210, installed: false, summary: 'ThinLTO & PGO profile merge toolchain utilities' },
  { name: 'tls13-mlkem768-certs', version: '2026.1-1', distro: 'arch', format: '.pkg.tar.zst', arch: 'any', sizeKb: 96, installed: false, summary: 'Root trust anchors for FIPS 203 hybrid TLS 1.3 handshakes' },
];

export const OMNIVAULT_VERSION_ART = [
  '  ┌─────┐   omnivault v1.0.0-NOS (multi-call binary)',
  ' /│    /│   Solarus (C89 PID 1) + Titan (C++20)',
  '┌─────┐ │   OMNI-SPEECH (AF_UNIX) // GPLv3',
  '│     │/    Clang LTO / PGO / BOLT  [web-runtime: Node 22]',
  '└─────┘     GCC LTO / IPA-PTA / PGO',
].join('\n');
