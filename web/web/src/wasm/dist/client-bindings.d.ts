// TypeScript bindings for emscripten-generated code.  Automatically generated at compile time.
declare namespace RuntimeExports {
  let HEAPU8: Uint8Array;
  namespace FS {
    export let root: any;
    export let mounts: any[];
    export let devices: {};
    export let streams: any[];
    export let nextInode: number;
    export let nameTable: any[];
    export let currentPath: string;
    export let initialized: boolean;
    export let ignorePermissions: boolean;
    export let syncFSRequests: number;
    export { ErrnoError };
    export { FSStream };
    export { FSNode };
    export function lookupPath(
      path: any,
      opts?: {},
    ):
      | {
        path: string;
        node?: undefined;
      }
      | {
        path: string;
        node: any;
      };
    export function getPath(node: any): any;
    export function hashName(parentid: any, name: any): number;
    export function hashAddNode(node: any): void;
    export function hashRemoveNode(node: any): void;
    export function lookupNode(parent: any, name: any): any;
    export function createNode(
      parent: any,
      name: any,
      mode: any,
      rdev?: any,
    ): any;
    export function destroyNode(node: any): void;
    export function isRoot(node: any): boolean;
    export function isMountpoint(node: any): boolean;
    export function isFile(mode: any): boolean;
    export function isDir(mode: any): boolean;
    export function isLink(mode: any): boolean;
    export function isChrdev(mode: any): boolean;
    export function isBlkdev(mode: any): boolean;
    export function isFIFO(mode: any): boolean;
    export function isSocket(mode: any): boolean;
    export function flagsToPermissionString(flag: any): string;
    export function nodePermissions(node: any, perms: any): 0 | 2;
    export function mayLookup(dir: any): any;
    export function mayCreate(dir: any, name: any): any;
    export function mayDelete(dir: any, name: any, isdir: any): any;
    export function mayOpen(node: any, flags: any): any;
    export function checkOpExists(op: any, err: any): any;
    export let MAX_OPEN_FDS: number;
    export function nextfd(): number;
    export function getStreamChecked(fd: any): any;
    export function getStream(fd: any): any;
    export function createStream(stream: any, fd?: number): any;
    export function closeStream(fd: any): void;
    export function dupStream(origStream: any, fd?: number): any;
    export function doSetAttr(stream: any, node: any, attr: any): void;
    export namespace chrdev_stream_ops {
      function open(stream: any): void;
      function llseek(): never;
    }
    export function major(dev: any): number;
    export function minor(dev: any): number;
    export function makedev(ma: any, mi: any): number;
    export function registerDevice(dev: any, ops: any): void;
    export function getDevice(dev: any): any;
    export function getMounts(mount: any): any[];
    export function syncfs(populate: any, callback: any): void;
    export function mount(type: any, opts: any, mountpoint: any): any;
    export function unmount(mountpoint: any): void;
    export function lookup(parent: any, name: any): any;
    export function mknod(path: any, mode: any, dev: any): any;
    export function statfs(path: any): any;
    export function statfsStream(stream: any): any;
    export function statfsNode(node: any): {
      bsize: number;
      frsize: number;
      blocks: number;
      bfree: number;
      bavail: number;
      files: any;
      ffree: number;
      fsid: number;
      flags: number;
      namelen: number;
    };
    export function create(path: any, mode?: number): any;
    export function mkdir(path: any, mode?: number): any;
    export function mkdirTree(path: any, mode?: number): void;
    export function mkdev(path: any, mode: any, dev?: any): any;
    export function symlink(oldpath: any, newpath: any): any;
    export function link(oldpath: any, newpath: any, flags: any): any;
    export function rename(old_path: any, new_path: any): void;
    export function rmdir(path: any): void;
    export function readdir(path: any): any;
    export function unlink(path: any): void;
    export function readlink(path: any): any;
    export function stat(path: any, dontFollow?: boolean): any;
    export function fstat(fd: any): any;
    export function lstat(path: any): any;
    export function doChmod(
      stream: any,
      node: any,
      mode: any,
      dontFollow?: boolean,
    ): void;
    export function chmod(path: any, mode: any, dontFollow?: boolean): void;
    export function lchmod(path: any, mode: any): void;
    export function fchmod(fd: any, mode: any): void;
    export function doChown(stream: any, node: any, dontFollow?: boolean): void;
    export function chown(
      path: any,
      uid: any,
      gid: any,
      dontFollow?: boolean,
    ): void;
    export function lchown(path: any, uid: any, gid: any): void;
    export function fchown(fd: any, uid: any, gid: any): void;
    export function doTruncate(stream: any, node: any, len: any): void;
    export function truncate(path: any, len: any): void;
    export function ftruncate(fd: any, len: any): void;
    export function utime(
      path: any,
      atime: any,
      mtime: any,
      dontFollow?: boolean,
    ): void;
    export function open(path: any, flags: any, mode?: number): any;
    export function close(stream: any): void;
    export function isClosed(stream: any): boolean;
    export function llseek(stream: any, offset: any, whence: any): any;
    export function read(
      stream: any,
      buffer: any,
      offset: any,
      length: any,
      position?: any,
    ): any;
    export function write(
      stream: any,
      buffer: any,
      offset: any,
      length: any,
      position?: any,
      canOwn?: any,
    ): any;
    export function mmap(
      stream: any,
      length: any,
      position: any,
      prot: any,
      flags: any,
    ): any;
    export function msync(
      stream: any,
      buffer: any,
      offset: any,
      length: any,
      mmapFlags: any,
    ): any;
    export function ioctl(stream: any, cmd: any, arg: any): any;
    export function readFile(path: any, opts?: {}): Uint8Array<any>;
    export function writeFile(path: any, data: any, opts?: {}): void;
    export function cwd(): any;
    export function chdir(path: any): void;
    export function createDefaultDirectories(): void;
    export function createDefaultDevices(): void;
    export function createSpecialDirectories(): void;
    export function createStandardStreams(
      input: any,
      output: any,
      error: any,
    ): void;
    export function staticInit(): void;
    export function init(input?: any, output?: any, error?: any): void;
    export function quit(): void;
    export function analyzePath(
      path: any,
      dontResolveLastLink?: boolean,
    ): {
      isRoot: boolean;
      exists: boolean;
      error: number;
      name: any;
      path: any;
      object: any;
      parentExists: boolean;
      parentPath: any;
      parentObject: any;
    };
    export function createPath(
      parent: any,
      path: any,
      canRead?: any,
      canWrite?: any,
    ): any;
    export function createFile(
      parent: any,
      name: any,
      properties: any,
      canRead?: any,
      canWrite?: any,
    ): any;
    export function createDataFile(
      parent: any,
      name: any,
      data?: any,
      canRead?: any,
      canWrite?: any,
      canOwn?: any,
    ): void;
    export function createDevice(
      parent: any,
      name: any,
      input?: any,
      output?: any,
    ): any;
    export function forceLoadFile(obj: any): boolean;
    export function createLazyFile(
      parent: any,
      name: any,
      url: any,
      canRead?: any,
      canWrite?: any,
    ): any;
  }
}
declare class ErrnoError extends Error {
  constructor(errno: any);
  errno: any;
  code: string;
}
declare class FSStream {
  shared: {};
  set object(val: any);
  get object(): any;
  node: any;
  get isRead(): boolean;
  get isWrite(): boolean;
  get isAppend(): number;
  set flags(val: any);
  get flags(): any;
  set position(val: any);
  get position(): any;
}
declare class FSNode {
  constructor(parent: any, name: any, mode: any, rdev: any);
  node_ops: {};
  stream_ops: {};
  readMode: number;
  writeMode: number;
  mounted: any;
  parent: any;
  mount: any;
  id: number;
  name: any;
  mode: any;
  rdev: any;
  atime: number;
  mtime: number;
  ctime: number;
  set read(val: boolean);
  get read(): boolean;
  set write(val: boolean);
  get write(): boolean;
  get isFolder(): any;
  get isDevice(): any;
  addListener(
    cb: any,
    exclusive?: boolean,
  ): {
    listeners: any;
    entry: {
      cb: any;
      exclusive: boolean;
    };
  };
  notifyListeners(flags: any): void;
  exclTurn: any;
}
interface WasmModule {}

type EmbindString =
  | ArrayBuffer
  | Uint8Array
  | Uint8ClampedArray
  | Int8Array
  | string;
export interface ClassHandle {
  isAliasOf(other: ClassHandle): boolean;
  delete(): void;
  deleteLater(): this;
  isDeleted(): boolean;
  // @ts-ignore - If targeting lower than ESNext, this symbol might not exist.
  [Symbol.dispose](): void;
  clone(): this;
}
export interface SessionUiBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  resize(_0: number, _1: number): void;
  loading(_0: boolean, _1: EmbindString): void;
  log(_0: EmbindString): void;
  media(_0: EmbindString): number;
  key(_0: number): number;
  clear(): void;
  redraw(): void;
  tick(_0: number): string | undefined;
}

export interface MirrorSessionBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  resetRender(): void;
  close(): void;
}

export interface AsciiRendererBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  dimensions(): any;
  render(_0: EmbindString, _1: number): any;
}

export type FacePixels = Uint8ClampedArray;

export type FaceValues = Float32Array;

export interface FaceFollowBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  reset(): void;
  detect(_0: FacePixels, _1: number, _2: number, _3: number): number;
  tick(_0: number, _1: boolean): FaceValues;
}

export type PatternPixels = Uint8ClampedArray;

export interface TestPatternBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  render(
    _0: number,
    _1: number,
    _2: number,
    _3: number,
    _4: boolean,
    _5: PatternPixels,
  ): boolean;
}

export type AudioSamples = Float32Array;

export type PcmSamples = Int16Array;

export type OpusBytes = Uint8Array;

export type NullableOpusBytes = Uint8Array | null;

export type NullablePcmSamples = Int16Array | null;

export interface AudioProcessorBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  process(_0: AudioSamples, _1: AudioSamples): number;
  processBatch(_0: any, _1: any): number;
}

export interface OpusCodecBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  encode(_0: PcmSamples): NullableOpusBytes;
  decode(_0: OpusBytes, _1: number): NullablePcmSamples;
}

export interface AudioSessionBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  process(_0: AudioSamples, _1: AudioSamples): any;
}

export type PeerBytes = Uint8Array;

export type NullablePeerBytes = Uint8Array | null;

export interface BrowserSessionBinding extends ClassHandle {
  valid(): boolean;
  ready(): boolean;
  error(): string;
  close(): void;
  process(_0: any): any;
  processBatch(_0: any): any;
}

export type ClientBytes = Uint8Array;

export interface ClientSessionBinding extends ClassHandle {
  valid(): boolean;
  packetTypes(): any;
  protocolInfo(): any;
  error(): number;
  close(): void;
  process(_0: any): any;
  processBatch(_0: any): any;
}

export type KeyInput = Uint8Array;

export type OpenPgpMetadataResult = {
  code: number;
  fingerprint?: string;
  keyId?: string;
  userId?: string;
};

export type KeyParseResult = {
  code: number;
  bytes: Uint8Array;
  frames: ErrorFrameResult[];
};

export type ErrorFrameResult = {
  code: number;
  message: string;
  file: string;
  fullFile: string;
  function: string;
  line: number;
};

export interface KeyParserBinding extends ClassHandle {}

export interface ErrorBinding extends ClassHandle {}

export interface AVStateBinding extends ClassHandle {
  valid(): boolean;
  close(): void;
  generation(): number;
  begin(): number;
  complete(_0: number): boolean;
  current(_0: number): boolean;
  active(): boolean;
  beginStop(): void;
  finishStop(): void;
}

export type DiscoverySnapshotValue = {
  state: number;
  terminal: boolean;
  error: string;
  name: string;
  joined: {
    participantId: Uint8Array;
    sessionId: Uint8Array;
    hostId: Uint8Array;
    turnUsername: string;
    turnPassword: string;
    serverAddress: string;
    serverPort: number;
    sessionType: number;
    quicPort: number;
    webtransportUrl: string;
  };
};

export type ProtocolBytes = Uint8Array;

export interface DiscoveryBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  process(_0: any): any;
  processBatch(_0: any): any;
  drainOutputs(): any;
}

export interface HandoffBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  process(_0: any): any;
}

export interface BrowserHostBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  addClient(): number;
  removeClient(_0: number): void;
  setLocalClient(_0: number): number;
  render(): number;
  renderAudio(): number;
  drainPackets(): any;
  receive(_0: number, _1: number, _2: ProtocolBytes): number;
}

export type OptionsPatch = Record<string, number | string | boolean>;

export type OptionsSnapshot = {
  revision: number;
  values: Record<string, number | string | boolean>;
} | null;

export interface OptionsBinding extends ClassHandle {}

export type RgbaBytes = Uint8Array | Uint8ClampedArray;

export type VisualizationSamples = Float32Array;

export interface MirrorFrameBinding extends ClassHandle {
  valid(): boolean;
  error(): number;
  close(): void;
  reset(): void;
  convert(
    _0: RgbaBytes,
    _1: number,
    _2: number,
    _3: boolean,
  ): string | undefined;
  processFrame(_0: RgbaBytes, _1: number, _2: number, _3: boolean): any;
  transform(_0: RgbaBytes, _1: number, _2: number): number;
  submitAudio(_0: VisualizationSamples, _1: number): void;
  renderAudio(_0: number, _1: number, _2: number): string | undefined;
}

interface EmbindModule {
  SessionUiBinding: {
    new(): SessionUiBinding;
    new(_0: boolean): SessionUiBinding;
    setAudio(_0: number): number;
    fps(): number;
    volume(): number;
  };
  MirrorSessionBinding: {
    new(_0: OptionsPatch): MirrorSessionBinding;
  };
  AsciiRendererBinding: {
    new(
      _0: number,
      _1: number,
      _2: number,
      _3: boolean,
      _4: number,
    ): AsciiRendererBinding;
  };
  FaceFollowBinding: {
    new(): FaceFollowBinding;
  };
  TestPatternBinding: {
    new(_0: number, _1: number): TestPatternBinding;
  };
  AudioProcessorBinding: {
    new(_0: number, _1: boolean, _2: number): AudioProcessorBinding;
    new(
      _0: number,
      _1: boolean,
      _2: number,
      _3: number,
    ): AudioProcessorBinding;
  };
  OpusCodecBinding: {
    new(_0: number, _1: number, _2: number, _3: number): OpusCodecBinding;
  };
  AudioSessionBinding: {
    new(
      _0: number,
      _1: boolean,
      _2: number,
      _3: number,
      _4: number,
    ): AudioSessionBinding;
  };
  BrowserSessionBinding: {
    new(
      _0: boolean,
      _1: number,
      _2: PeerBytes,
      _3: PeerBytes,
      _4: PeerBytes,
    ): BrowserSessionBinding;
  };
  ClientSessionBinding: {
    new(_0: OptionsPatch): ClientSessionBinding;
    errorAction(_0: number): number;
  };
  KeyParserBinding: {
    openpgpMetadata(_0: boolean, _1: KeyInput): OpenPgpMetadataResult;
    parse(_0: number, _1: boolean, _2: KeyInput): KeyParseResult;
    error(): string;
  };
  ErrorBinding: {
    dismiss(): void;
    snapshot(): number;
    frame(_0: number): ErrorFrameResult;
  };
  AVStateBinding: {
    new(): AVStateBinding;
  };
  DiscoveryBinding: {
    new(): DiscoveryBinding;
  };
  HandoffBinding: {
    new(_0: ProtocolBytes, _1: ProtocolBytes): HandoffBinding;
  };
  BrowserHostBinding: {
    new(): BrowserHostBinding;
  };
  OptionsBinding: {
    revision(): number;
    patch(_0: OptionsPatch, _1: number): number;
    read(): OptionsSnapshot;
    help(_0: number, _1: EmbindString): string | undefined;
  };
  MirrorFrameBinding: {
    new(): MirrorFrameBinding;
    transformRequired(): number;
  };
}

export type MainModule = WasmModule & typeof RuntimeExports & EmbindModule;
export default function MainModuleFactory(
  options?: unknown,
): Promise<MainModule>;
