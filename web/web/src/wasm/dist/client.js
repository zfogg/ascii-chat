async function ClientModule(moduleArg = {}) {
  var Module = moduleArg;
  (function() {
    function humanReadableVersionToPacked(str) {
      str = str.split("-")[0];
      let vers = str.split(".").slice(0, 3);
      while (vers.length < 3) vers.push("00");
      vers = vers.map((n) => n.padStart(2, "0"));
      return vers.join("");
    }
    const packedVersionToHumanReadable = (n) => [(n / 1e4) | 0, ((n / 100) | 0) % 100, n % 100].join(".");
    if (
      typeof process !== "undefined"
      && !process.versions?.bun
      && typeof Deno === "undefined"
    ) {
      const currentNodeVersion = process.versions?.node
        ? humanReadableVersionToPacked(process.versions.node)
        : 2147483647;
      if (currentNodeVersion < 2147483647) {
        throw new Error(
          "not compiled for this environment (did you build to HTML and try to run it not on the web, or set ENVIRONMENT to something - like node - and run it someplace else - like on the web?)",
        );
      }
      if (currentNodeVersion < 2147483647) {
        throw new Error(
          `This emscripten-generated code requires node v${packedVersionToHumanReadable(2147483647)} (detected v${
            packedVersionToHumanReadable(currentNodeVersion)
          })`,
        );
      }
    }
    const userAgent = typeof navigator !== "undefined" && navigator.userAgent;
    if (!userAgent) return;
    const currentSafariVersion = userAgent.includes("Safari/")
        && !userAgent.includes("Chrome/")
        && userAgent.match(/Version\/(\d+\.?\d*\.?\d*)/)
      ? humanReadableVersionToPacked(
        userAgent.match(/Version\/(\d+\.?\d*\.?\d*)/)[1],
      )
      : 2147483647;
    if (currentSafariVersion < 150400) {
      throw new Error(
        `This emscripten-generated code requires Safari v${
          packedVersionToHumanReadable(150400)
        } (detected v${currentSafariVersion})`,
      );
    }
    const currentFirefoxVersion = userAgent.match(/Firefox\/(\d+(?:\.\d+)?)/)
      ? parseFloat(userAgent.match(/Firefox\/(\d+(?:\.\d+)?)/)[1])
      : 2147483647;
    if (currentFirefoxVersion < 114) {
      throw new Error(
        `This emscripten-generated code requires Firefox v114 (detected v${currentFirefoxVersion})`,
      );
    }
    const currentChromeVersion = userAgent.match(/Chrome\/(\d+(?:\.\d+)?)/)
      ? parseFloat(userAgent.match(/Chrome\/(\d+(?:\.\d+)?)/)[1])
      : 2147483647;
    if (currentChromeVersion < 93) {
      throw new Error(
        `This emscripten-generated code requires Chrome v93 (detected v${currentChromeVersion})`,
      );
    }
  })();
  var ENVIRONMENT_IS_WEB = !!globalThis.window;
  var ENVIRONMENT_IS_WORKER = !!globalThis.WorkerGlobalScope;
  var ENVIRONMENT_IS_NODE = globalThis.process?.versions?.node
    && globalThis.process?.type != "renderer";
  var ENVIRONMENT_IS_SHELL = !ENVIRONMENT_IS_WEB && !ENVIRONMENT_IS_NODE && !ENVIRONMENT_IS_WORKER;
  var ENVIRONMENT_IS_PTHREAD = ENVIRONMENT_IS_WORKER && globalThis.name?.startsWith("em-pthread");
  if (ENVIRONMENT_IS_PTHREAD) {
    assert(
      !globalThis.moduleLoaded,
      "module should only be loaded once on each pthread worker",
    );
    globalThis.moduleLoaded = true;
  }
  var thisProgram = "./this.program";
  var quit_ = (status, toThrow) => {
    throw toThrow;
  };
  var _scriptName = import.meta.url;
  var scriptDirectory = "";
  function locateFile(path) {
    if (Module["locateFile"]) {
      return Module["locateFile"](path, scriptDirectory);
    }
    return scriptDirectory + path;
  }
  var readAsync, readBinary;
  if (ENVIRONMENT_IS_SHELL);
  else if (ENVIRONMENT_IS_WEB || ENVIRONMENT_IS_WORKER) {
    try {
      scriptDirectory = new URL(".", _scriptName).href;
    } catch {}
    if (!(globalThis.window || globalThis.WorkerGlobalScope)) {
      throw new Error(
        "not compiled for this environment (did you build to HTML and try to run it not on the web, or set ENVIRONMENT to something - like node - and run it someplace else - like on the web?)",
      );
    }
    if (ENVIRONMENT_IS_WORKER) {
      readBinary = (url) => {
        var xhr = new XMLHttpRequest();
        xhr.open("GET", url, false);
        xhr.responseType = "arraybuffer";
        xhr.send(null);
        return new Uint8Array(xhr.response);
      };
    }
    readAsync = async (url) => {
      assert(!isFileURI(url), "readAsync does not work with file:// URLs");
      var response = await fetch(url, { credentials: "same-origin" });
      if (response.ok) return response.arrayBuffer();
      throw new Error(response.status + " : " + response.url);
    };
  } else throw new Error("environment detection error");
  var out = console.log.bind(console);
  var err = console.error.bind(console);
  assert(
    ENVIRONMENT_IS_WEB || ENVIRONMENT_IS_WORKER || ENVIRONMENT_IS_NODE,
    "pthreads do not work in this environment yet (need Web Workers, or an alternative to them)",
  );
  assert(
    !ENVIRONMENT_IS_NODE,
    "node environment detected but not enabled at build time (add `node` to `-sENVIRONMENT` to enable)",
  );
  assert(
    !ENVIRONMENT_IS_SHELL,
    "shell environment detected but not enabled at build time (add `shell` to `-sENVIRONMENT` to enable)",
  );
  if (!globalThis.WebAssembly) err("no native wasm support detected");
  var wasmModule;
  var ABORT = false;
  var EXITSTATUS;
  function assert(condition, text) {
    if (!condition) abort("Assertion failed" + (text ? ": " + text : ""));
  }
  var isFileURI = (filename) => filename.startsWith("file://");
  class EmscriptenEH {}
  class EmscriptenSjLj extends EmscriptenEH {}
  function dbg(...args) {
    if (false) return;
    console.warn(...args);
  }
  (() => {
    const h16 = new Int16Array(1);
    const h8 = new Int8Array(h16.buffer);
    h16[0] = 25459;
    if (h8[0] !== 115 || h8[1] !== 99) {
      abort(
        "Runtime error: expected the system to be little-endian! (Run with -sSUPPORT_BIG_ENDIAN to bypass)",
      );
    }
  })();
  function consumedModuleProp(prop) {
    let value = Module[prop];
    const msg =
      `Attempt to modify \`Module.${prop}\` after it has already been processed.  This can happen, for example, when code is injected via '--post-js' rather than '--pre-js'`;
    if (Array.isArray(value)) {
      value = new Proxy(value, {
        set(target, key, val) {
          abort(msg);
          return false;
        },
        defineProperty(target, key, descriptor) {
          abort(msg);
          return false;
        },
        deleteProperty(target, key) {
          abort(msg);
          return false;
        },
      });
    }
    Object.defineProperty(Module, prop, {
      configurable: true,
      get() {
        return value;
      },
      set() {
        abort(msg);
      },
    });
  }
  function makeInvalidEarlyAccess(name) {
    return () =>
      assert(
        false,
        `call to '${name}' via reference taken before Wasm module initialization`,
      );
  }
  function ignoredModuleProp(prop) {
    if (Object.getOwnPropertyDescriptor(Module, prop)) {
      abort(
        `\`Module.${prop}\` was supplied but \`${prop}\` not included in INCOMING_MODULE_JS_API`,
      );
    }
  }
  function isExportedByForceFilesystem(name) {
    return (
      name === "FS_createPath"
      || name === "FS_createDataFile"
      || name === "FS_createPreloadedFile"
      || name === "FS_preloadFile"
      || name === "FS_unlink"
      || name === "addRunDependency"
      || name === "FS_createLazyFile"
      || name === "FS_createDevice"
      || name === "removeRunDependency"
    );
  }
  function unexportedRuntimeSymbol(sym) {
    if (ENVIRONMENT_IS_PTHREAD) return;
    if (!Object.getOwnPropertyDescriptor(Module, sym)) {
      Object.defineProperty(Module, sym, {
        configurable: true,
        get() {
          let msg = `'${sym}' was not exported. add it to EXPORTED_RUNTIME_METHODS (see the Emscripten FAQ)`;
          if (isExportedByForceFilesystem(sym)) {
            msg += ". Alternatively, forcing filesystem support (-sFORCE_FILESYSTEM) can export this for you";
          }
          abort(msg);
        },
      });
    }
  }
  var workerID = 0;
  (function() {
    function getLogPrefix() {
      let t = 0;
      if (runtimeInitialized && typeof _pthread_self !== "undefined") {
        t = _pthread_self();
      }
      return `w:${workerID},t:${ptrToString(t)}:`;
    }
    const origDbg = dbg;
    dbg = (...args) => origDbg(getLogPrefix(), ...args);
  })();
  function writeStackCookie() {
    let max = _emscripten_stack_get_end();
    assert((max & 3) == 0);
    if (max == 0) max += 4;
    (growMemViews(), HEAPU32)[max >> 2] = 34821223;
    (growMemViews(), HEAPU32)[(max + 4) >> 2] = 2310721022;
    (growMemViews(), HEAPU32)[0] = 1668509029;
  }
  function u32ToHexString(num) {
    return "0x" + (num >>> 0).toString(16).padStart(8, "0");
  }
  function checkStackCookie() {
    if (ABORT) return;
    let max = _emscripten_stack_get_end();
    if (max == 0) max += 4;
    const val1 = (growMemViews(), HEAPU32)[max >> 2];
    const val2 = (growMemViews(), HEAPU32)[(max + 4) >> 2];
    if (val1 != 34821223 || val2 != 2310721022) {
      abort(
        `Stack overflow! Stack cookie has been overwritten at ${ptrToString(max)}, expected hex dwords ${
          u32ToHexString(2310721022)
        } and ${u32ToHexString(34821223)}, but received ${u32ToHexString(val2)} ${u32ToHexString(val1)}`,
      );
    }
    if ((growMemViews(), HEAPU32)[0] != 1668509029) {
      abort(
        "Runtime error: The application has corrupted its heap memory area (address zero)!",
      );
    }
  }
  function growMemViews() {
    if (wasmMemory.buffer != HEAP8.buffer) updateMemoryViews();
  }
  var runtimeInitialized = false;
  function getMemoryBuffer() {
    return wasmMemory.buffer;
  }
  function updateMemoryViews() {
    if (HEAP8?.buffer?.growable) return;
    var b = getMemoryBuffer();
    HEAP8 = new Int8Array(b);
    HEAP16 = new Int16Array(b);
    Module["HEAPU8"] = HEAPU8 = new Uint8Array(b);
    HEAPU16 = new Uint16Array(b);
    HEAP32 = new Int32Array(b);
    HEAPU32 = new Uint32Array(b);
    HEAPF32 = new Float32Array(b);
    HEAPF64 = new Float64Array(b);
    HEAP64 = new BigInt64Array(b);
    HEAPU64 = new BigUint64Array(b);
  }
  assert(
    globalThis.Int32Array
      && globalThis.Float64Array
      && Int32Array.prototype.subarray
      && Int32Array.prototype.set,
    "JS engine does not provide full typed array support",
  );
  function preRun() {
    assert(!ENVIRONMENT_IS_PTHREAD);
    var preRun = Module["preRun"];
    if (preRun) {
      if (typeof preRun === "function") preRun = [preRun];
      onPreRuns.push(...preRun);
    }
    consumedModuleProp("preRun");
    callRuntimeCallbacks(onPreRuns);
  }
  function initRuntime() {
    assert(!runtimeInitialized);
    runtimeInitialized = true;
    if (ENVIRONMENT_IS_PTHREAD) return;
    checkStackCookie();
    if (!Module["noFSInit"] && !FS.initialized) FS.init();
    TTY.init();
    wasmExports["__wasm_call_ctors"]();
    FS.ignorePermissions = false;
    checkStackCookie();
  }
  function postRun() {
    checkStackCookie();
    var postRun = Module["postRun"];
    if (postRun) {
      if (typeof postRun === "function") postRun = [postRun];
      onPostRuns.push(...postRun);
    }
    consumedModuleProp("postRun");
    callRuntimeCallbacks(onPostRuns);
  }
  function abort(what) {
    Module["onAbort"]?.(what);
    what = `Aborted(${what})`;
    err(what);
    ABORT = true;
    throw new WebAssembly.RuntimeError(what);
  }
  function createExportWrapper(name, func, nargs) {
    assert(func);
    return (...args) => {
      assert(
        runtimeInitialized,
        `native function \`${name}\` called before runtime initialization`,
      );
      assert(
        args.length <= nargs,
        `native function \`${name}\` called with ${args.length} args but expects ${nargs}`,
      );
      return func(...args);
    };
  }
  var wasmBinaryFile;
  function findWasmBinary() {
    if (Module["locateFile"]) return locateFile("client.wasm");
    return new URL("client.wasm", import.meta.url).href;
  }
  function getBinarySync(file) {
    if (readBinary) return readBinary(file);
    throw "both async and sync fetching of the wasm failed";
  }
  async function getWasmBinary(binaryFile) {
    if (true) {
      try {
        return await readAsync(binaryFile);
      } catch {}
    }
    return getBinarySync(binaryFile);
  }
  async function instantiateArrayBuffer(binaryFile, imports) {
    try {
      var binary = await getWasmBinary(binaryFile);
      var instance = await WebAssembly.instantiate(binary, imports);
      return instance;
    } catch (reason) {
      err(`failed to asynchronously prepare wasm: ${reason}`);
      if (isFileURI(binaryFile)) {
        err(
          `warning: Loading from a file URI (${binaryFile}) is not supported in most browsers. See https://emscripten.org/docs/getting_started/FAQ.html#how-do-i-run-a-local-webserver-for-testing-why-does-my-program-stall-in-downloading-or-preparing`,
        );
      }
      abort(reason);
    }
  }
  async function instantiateAsync(binary, binaryFile, imports) {
    if (!binary) {
      try {
        var response = fetch(binaryFile, { credentials: "same-origin" });
        var instantiationResult = await WebAssembly.instantiateStreaming(
          response,
          imports,
        );
        return instantiationResult;
      } catch (reason) {
        err(`wasm streaming compile failed: ${reason}`);
        err("falling back to ArrayBuffer instantiation");
      }
    }
    return instantiateArrayBuffer(binaryFile, imports);
  }
  function getWasmImports() {
    assignWasmImports();
    var imports = { env: wasmImports, wasi_snapshot_preview1: wasmImports };
    return imports;
  }
  async function createWasm() {
    function receiveInstance(instance, module) {
      wasmExports = instance.exports;
      registerTLSInit(wasmExports["_emscripten_tls_init"]);
      assignWasmExports(wasmExports);
      wasmModule = module;
      return wasmExports;
    }
    var trueModule = Module;
    var info = getWasmImports();
    var instantiateWasm = Module["instantiateWasm"];
    if (instantiateWasm) {
      return new Promise((resolve) => {
        try {
          instantiateWasm(info, (inst, mod) => resolve(receiveInstance(inst, mod)));
        } catch (e) {
          err(`Module.instantiateWasm callback failed with error: ${e}`);
          throw e;
        }
      });
    }
    if (ENVIRONMENT_IS_PTHREAD) {
      assert(
        wasmModule,
        "wasmModule should have been received via postMessage",
      );
      var instance = new WebAssembly.Instance(wasmModule, getWasmImports());
      return receiveInstance(instance, wasmModule);
    }
    wasmBinaryFile ??= findWasmBinary();
    var result = await instantiateAsync(void 0, wasmBinaryFile, info);
    var exports = (function(result) {
      assert(
        Module === trueModule,
        "the Module object should not be replaced during async compilation - perhaps the order of HTML elements is wrong?",
      );
      trueModule = null;
      return receiveInstance(result["instance"], result["module"]);
    })(result);
    return exports;
  }
  class ExitStatus {
    name = "ExitStatus";
    constructor(status) {
      this.message = `Program terminated with exit(${status})`;
      this.status = status;
    }
  }
  var HEAP32;
  var HEAP8;
  var HEAPU32;
  var callRuntimeCallbacks = (callbacks) => {
    while (callbacks.length > 0) callbacks.shift()(Module);
  };
  var onPreRuns = [];
  var addOnPreRun = (cb) => onPreRuns.push(cb);
  var dependenciesPromise = null;
  var dependenciesPromiseResolve = null;
  var resolveRunDependencies = async () => dependenciesPromise;
  var runDependencies = 0;
  var runDependencyTracking = {};
  var runDependencyWatcher = null;
  var removeRunDependency = (id) => {
    runDependencies--;
    Module["monitorRunDependencies"]?.(runDependencies);
    assert(id, "removeRunDependency requires an ID");
    assert(runDependencyTracking[id]);
    delete runDependencyTracking[id];
    if (!runDependencies) {
      if (runDependencyWatcher !== null) {
        clearInterval(runDependencyWatcher);
        runDependencyWatcher = null;
      }
      dependenciesPromiseResolve();
    }
  };
  var addRunDependency = (id) => {
    if (!runDependencies) {
      dependenciesPromise = new Promise(
        (resolve) => (dependenciesPromiseResolve = resolve),
      );
    }
    runDependencies++;
    Module["monitorRunDependencies"]?.(runDependencies);
    assert(id, "addRunDependency requires an ID");
    assert(!runDependencyTracking[id]);
    runDependencyTracking[id] = 1;
    if (!runDependencyWatcher && globalThis.setInterval) {
      runDependencyWatcher = setInterval(() => {
        if (ABORT) {
          clearInterval(runDependencyWatcher);
          runDependencyWatcher = null;
          return;
        }
        var shown = false;
        for (var dep in runDependencyTracking) {
          if (!shown) {
            shown = true;
            err("still waiting on run dependencies:");
          }
          err(`dependency: ${dep}`);
        }
        if (shown) err("(end of list)");
      }, 1e4);
    }
  };
  var handleException = (e) => {
    if (e instanceof ExitStatus || e == "unwind") return EXITSTATUS;
    checkStackCookie();
    if (e instanceof WebAssembly.RuntimeError) {
      if (_emscripten_stack_get_current() <= 0) {
        err(
          "Stack overflow detected.  You can try increasing -sSTACK_SIZE (currently set to 2097152)",
        );
      }
    }
    quit_(0, e);
  };
  var runtimeKeepaliveCounter = 0;
  var keepRuntimeAlive = () => noExitRuntime || runtimeKeepaliveCounter > 0;
  var HEAP64;
  var HEAPF64;
  var stackAlloc = (sz) => __emscripten_stack_alloc(sz);
  var serializeProxiedArgs = (callArgs) => {
    var bufSize = 8 * callArgs.length * 2;
    var args = stackAlloc(bufSize);
    var b = args >> 3;
    for (var arg of callArgs) {
      if (typeof arg === "bigint") {
        (growMemViews(), HEAP64)[b++] = 1n;
        (growMemViews(), HEAP64)[b++] = arg;
      } else {
        (growMemViews(), HEAP64)[b++] = 0n;
        (growMemViews(), HEAPF64)[b++] = arg;
      }
    }
    return [args, bufSize];
  };
  var stackRestore = (val) => __emscripten_stack_restore(val);
  var stackSave = () => _emscripten_stack_get_current();
  var withStackSave = (f) => {
    var stack = stackSave();
    var ret = f();
    stackRestore(stack);
    return ret;
  };
  var proxyToMainThread = (funcIndex, emAsmAddr, proxyMode, ...callArgs) =>
    withStackSave(() => {
      var [bufPtr, bufSize] = serializeProxiedArgs(callArgs);
      return __emscripten_run_js_on_main_thread(
        funcIndex,
        emAsmAddr,
        bufSize,
        bufPtr,
        proxyMode,
      );
    });
  function exitOnMainThread(returnCode) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(0, 0, 0, returnCode);
    _exit(returnCode);
  }
  function _proc_exit(code) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(1, 0, 1, code);
    EXITSTATUS = code;
    if (!keepRuntimeAlive()) {
      PThread.terminateAllThreads();
      Module["onExit"]?.(code);
      ABORT = true;
    }
    quit_(0, new ExitStatus(code));
  }
  var maybeExit = () => {
    if (!keepRuntimeAlive()) {
      try {
        if (ENVIRONMENT_IS_PTHREAD) {
          if (_pthread_self()) __emscripten_thread_exit(EXITSTATUS);
          return;
        }
        _exit(EXITSTATUS);
      } catch (e) {
        handleException(e);
      }
    }
  };
  var callUserCallback = (func, ...args) => {
    if (ABORT) {
      err(
        "user callback triggered after runtime exited or application aborted.  Ignoring.",
      );
      return;
    }
    try {
      return func(...args);
    } catch (e) {
      handleException(e);
    } finally {
      maybeExit();
    }
  };
  var waitAsyncPolyfilled = !Atomics.waitAsync;
  var __emscripten_thread_mailbox_await = (pthread_ptr) => {
    if (!waitAsyncPolyfilled) {
      var wait = Atomics.waitAsync(
        (growMemViews(), HEAP32),
        pthread_ptr >> 2,
        pthread_ptr,
      );
      assert(wait.async);
      wait.value.then(checkMailbox);
      var waitingAsync = pthread_ptr + 112;
      Atomics.store((growMemViews(), HEAP32), waitingAsync >> 2, 1);
    }
  };
  var checkMailbox = () => {
    var pthread_ptr = _pthread_self();
    if (!pthread_ptr) return;
    callUserCallback(() => {
      __emscripten_thread_mailbox_await(pthread_ptr);
      __emscripten_check_mailbox();
    });
  };
  var cleanupThread = (pthread_ptr) => {
    assert(
      !ENVIRONMENT_IS_PTHREAD,
      "cleanupThread() should only be called from the main thread",
    );
    assert(pthread_ptr, "null pthread_ptr passed to cleanupThread");
    var worker = PThread.pthreads[pthread_ptr];
    assert(worker);
    PThread.returnWorkerToPool(worker);
  };
  function ptrToString(ptr) {
    assert(
      typeof ptr === "number",
      "ptrToString expects a number, got " + typeof ptr,
    );
    ptr >>>= 0;
    return "0x" + ptr.toString(16).padStart(8, "0");
  }
  var spawnThread = (threadParams) => {
    assert(
      !ENVIRONMENT_IS_PTHREAD,
      "spawnThread() should only be called from the main thread",
    );
    assert(
      threadParams.pthread_ptr,
      "spawnThread called with null pthread ptr",
    );
    var worker = PThread.getNewWorker();
    if (!worker) return 6;
    assert(!worker.pthread_ptr);
    PThread.pthreads[threadParams.pthread_ptr] = worker;
    worker.pthread_ptr = threadParams.pthread_ptr;
    var msg = {
      cmd: 2,
      start_routine: threadParams.startRoutine,
      arg: threadParams.arg,
      pthread_ptr: threadParams.pthread_ptr,
    };
    worker.postMessage(msg, threadParams.transferList);
    return 0;
  };
  var terminateWorker = (worker) => {
    worker.terminate();
    worker.onmessage = (e) => {
      var cmd = e.data.cmd;
      err(
        `received "${cmd}" command from terminated worker: ${worker.workerID}`,
      );
    };
  };
  var wasmMemory;
  var PThread = {
    unusedWorkers: [],
    tlsInitFunctions: [],
    pthreads: {},
    nextWorkerID: 1,
    init() {
      if (!ENVIRONMENT_IS_PTHREAD) PThread.initMainThread();
    },
    initMainThread() {
      var pthreadPoolSize = Module["pthreadPoolSize"] ?? 4;
      while (pthreadPoolSize--) PThread.allocateUnusedWorker();
      addOnPreRun(async () => {
        var pthreadPoolReady = PThread.loadWasmModuleToAllWorkers();
        addRunDependency("loading-workers");
        await pthreadPoolReady;
        removeRunDependency("loading-workers");
      });
    },
    terminateAllThreads: () => {
      assert(
        !ENVIRONMENT_IS_PTHREAD,
        "terminateAllThreads() should only be called from the main thread",
      );
      for (var worker of Object.values(PThread.pthreads)) {
        terminateWorker(worker);
      }
      for (var worker of PThread.unusedWorkers) terminateWorker(worker);
      PThread.unusedWorkers = [];
      PThread.pthreads = {};
    },
    clearMailboxAwait: (pthread_ptr) => {
      if (!waitAsyncPolyfilled) {
        Atomics.notify((growMemViews(), HEAP32), pthread_ptr >> 2);
      }
    },
    terminateRuntime: () => {
      assert(
        !ENVIRONMENT_IS_PTHREAD,
        "terminateRuntime() should only be called from the main thread",
      );
      PThread.terminateAllThreads();
      var pthread_ptr = _pthread_self();
      ___set_thread_state(0, 0, 0, 1);
      PThread.clearMailboxAwait(pthread_ptr);
    },
    returnWorkerToPool: (worker) => {
      var pthread_ptr = worker.pthread_ptr;
      delete PThread.pthreads[pthread_ptr];
      PThread.unusedWorkers.push(worker);
      worker.pthread_ptr = 0;
      PThread.clearMailboxAwait(pthread_ptr);
      __emscripten_thread_free_data(pthread_ptr);
    },
    threadInitTLS() {
      PThread.tlsInitFunctions.forEach((f) => f());
    },
    loadWasmModuleToWorker: (worker) =>
      new Promise((onFinishedLoading) => {
        worker.onmessage = (e) => {
          var d = e.data;
          var cmd = d.cmd;
          if (d.targetThread && d.targetThread != _pthread_self()) {
            var targetWorker = PThread.pthreads[d.targetThread];
            if (!targetWorker) {
              err(
                `worker sent message (${cmd}) to pthread (${d.targetThread}) that no longer exists`,
              );
            }
            targetWorker?.postMessage(d);
            return;
          }
          if (d === "setimmediate" || d === "_si") {
            worker.postMessage(d);
            return;
          }
          switch (cmd) {
            case 4:
              checkMailbox();
              break;
            case 5:
              spawnThread(d);
              break;
            case 6:
              callUserCallback(() => cleanupThread(d.thread));
              break;
            case 3:
              onFinishedLoading(worker);
              break;
            case 9:
              Module[d.handler](...d.args);
              break;
            default:
              if (cmd) err(`worker sent an unknown command ${cmd}`);
          }
        };
        worker.onerror = (e) => {
          var message = "worker sent an error!";
          if (worker.pthread_ptr) {
            message = `Pthread ${ptrToString(worker.pthread_ptr)} sent an error!`;
          }
          err(`${message} ${e.filename}:${e.lineno}: ${e.message}`);
          throw e;
        };
        assert(
          wasmMemory instanceof WebAssembly.Memory,
          "wasmMemory should have been loaded by now",
        );
        assert(
          wasmModule instanceof WebAssembly.Module,
          "wasmModule should have been loaded by now",
        );
        var handlers = [];
        for (var handler of ["onExit", "onAbort", "print", "printErr"]) {
          if (Module.propertyIsEnumerable(handler)) handlers.push(handler);
        }
        worker.postMessage({
          cmd: 1,
          handlers,
          wasmMemory,
          wasmModule,
          workerID: worker.workerID,
        });
      }),
    async loadWasmModuleToAllWorkers() {
      if (ENVIRONMENT_IS_PTHREAD) return;
      let pthreadPoolReady = Promise.all(
        PThread.unusedWorkers.map(PThread.loadWasmModuleToWorker),
      );
      return pthreadPoolReady;
    },
    allocateUnusedWorker() {
      var worker;
      worker = new Worker(new URL("client.js", import.meta.url), {
        type: "module",
        name: "em-pthread-" + PThread.nextWorkerID,
      });
      worker.workerID = PThread.nextWorkerID++;
      PThread.unusedWorkers.push(worker);
      return worker;
    },
    getNewWorker() {
      if (PThread.unusedWorkers.length == 0) {
        err(
          "Tried to spawn a new thread, but the thread pool is exhausted.\nThis might result in a deadlock unless some threads eventually exit or the code explicitly breaks out to the event loop.\nIf you want to increase the pool size, use setting `-sPTHREAD_POOL_SIZE=...`.\nIf you want to throw an explicit error instead of the risk of deadlocking in those cases, use setting `-sPTHREAD_POOL_SIZE_STRICT=2`.",
        );
        var newWorker = PThread.allocateUnusedWorker();
        PThread.loadWasmModuleToWorker(newWorker);
      }
      return PThread.unusedWorkers.pop();
    },
  };
  var onPostRuns = [];
  function establishStackSpace(pthread_ptr) {
    var stackHigh = (growMemViews(), HEAPU32)[(pthread_ptr + 48) >> 2];
    var stackSize = (growMemViews(), HEAPU32)[(pthread_ptr + 52) >> 2];
    var stackLow = stackHigh - stackSize;
    assert(stackHigh != 0);
    assert(stackLow != 0);
    assert(stackHigh > stackLow, "stackHigh must be higher then stackLow");
    _emscripten_stack_set_limits(stackHigh, stackLow);
    stackRestore(stackHigh);
    writeStackCookie();
  }
  var wasmTableMirror = [];
  var getWasmTableEntry = (funcPtr) => {
    var func = wasmTableMirror[funcPtr];
    if (!func) wasmTableMirror[funcPtr] = func = wasmTable.get(funcPtr);
    assert(wasmTable.get(funcPtr) == func, "table mirror is out of date");
    return func;
  };
  var invokeEntryPoint = (ptr, arg) => {
    runtimeKeepaliveCounter = 0;
    noExitRuntime = 0;
    var result = getWasmTableEntry(ptr)(arg);
    checkStackCookie();
    (function(result) {
      if (keepRuntimeAlive()) {
        EXITSTATUS = result;
        return;
      }
      __emscripten_thread_exit(result);
    })(result);
  };
  var noExitRuntime = true;
  var registerTLSInit = (tlsInitFunc) => PThread.tlsInitFunctions.push(tlsInitFunc);
  var warnOnce = (text) => {
    warnOnce.shown ||= {};
    if (!warnOnce.shown[text]) {
      warnOnce.shown[text] = 1;
      err(text);
    }
  };
  var HEAPU8;
  var UTF8Decoder = globalThis.TextDecoder && new TextDecoder();
  var findStringEnd = (heapOrArray, idx, maxBytesToRead, ignoreNul) => {
    var maxIdx = idx + maxBytesToRead;
    if (ignoreNul) return maxIdx;
    while (heapOrArray[idx] && !(idx >= maxIdx)) ++idx;
    return idx;
  };
  var UTF8ArrayToString = (heapOrArray, idx = 0, maxBytesToRead, ignoreNul) => {
    var endPtr = findStringEnd(heapOrArray, idx, maxBytesToRead, ignoreNul);
    if (endPtr - idx > 16 && heapOrArray.buffer && UTF8Decoder) {
      return UTF8Decoder.decode(
        heapOrArray.buffer instanceof ArrayBuffer
          ? heapOrArray.subarray(idx, endPtr)
          : heapOrArray.slice(idx, endPtr),
      );
    }
    var str = "";
    while (idx < endPtr) {
      var u0 = heapOrArray[idx++];
      if (!(u0 & 128)) {
        str += String.fromCharCode(u0);
        continue;
      }
      var u1 = heapOrArray[idx++] & 63;
      if ((u0 & 224) == 192) {
        str += String.fromCharCode(((u0 & 31) << 6) | u1);
        continue;
      }
      var u2 = heapOrArray[idx++] & 63;
      if ((u0 & 240) == 224) u0 = ((u0 & 15) << 12) | (u1 << 6) | u2;
      else {
        if ((u0 & 248) != 240) {
          warnOnce(
            `Invalid UTF-8 leading byte ${
              ptrToString(u0)
            } encountered when deserializing a UTF-8 string in wasm memory to a JS string!`,
          );
        }
        u0 = ((u0 & 7) << 18) | (u1 << 12) | (u2 << 6) | (heapOrArray[idx++] & 63);
      }
      if (u0 < 65536) str += String.fromCharCode(u0);
      else {
        var ch = u0 - 65536;
        str += String.fromCharCode(55296 | (ch >> 10), 56320 | (ch & 1023));
      }
    }
    return str;
  };
  var UTF8ToString_cache = {};
  var UTF8ToString = (ptr, maxBytesToRead, ignoreNul) => {
    assert(
      typeof ptr === "number",
      `UTF8ToString expects a number (got ${typeof ptr})`,
    );
    var useCache = maxBytesToRead == null && ptr >= 1024 && ptr < 1732993;
    if (useCache) {
      var rtn = UTF8ToString_cache[ptr];
      if (rtn != null) return rtn;
    }
    rtn = ptr
      ? UTF8ArrayToString(
        (growMemViews(), HEAPU8),
        ptr,
        maxBytesToRead,
        ignoreNul,
      )
      : "";
    if (useCache) UTF8ToString_cache[ptr] = rtn;
    return rtn;
  };
  var ___assert_fail = (condition, filename, line, func) =>
    abort(
      `Assertion failed: ${UTF8ToString(condition)}, at: `
        + [
          filename ? UTF8ToString(filename) : "unknown filename",
          line,
          func ? UTF8ToString(func) : "unknown function",
        ],
    );
  class ExceptionInfo {
    constructor(excPtr) {
      this.excPtr = excPtr;
      this.ptr = excPtr - 24;
    }
    set_type(type) {
      (growMemViews(), HEAPU32)[(this.ptr + 4) >> 2] = type;
    }
    get_type() {
      return (growMemViews(), HEAPU32)[(this.ptr + 4) >> 2];
    }
    set_destructor(destructor) {
      (growMemViews(), HEAPU32)[(this.ptr + 8) >> 2] = destructor;
    }
    get_destructor() {
      return (growMemViews(), HEAPU32)[(this.ptr + 8) >> 2];
    }
    set_caught(caught) {
      caught = caught ? 1 : 0;
      (growMemViews(), HEAP8)[this.ptr + 12] = caught;
    }
    get_caught() {
      return (growMemViews(), HEAP8)[this.ptr + 12] != 0;
    }
    set_rethrown(rethrown) {
      rethrown = rethrown ? 1 : 0;
      (growMemViews(), HEAP8)[this.ptr + 13] = rethrown;
    }
    get_rethrown() {
      return (growMemViews(), HEAP8)[this.ptr + 13] != 0;
    }
    init(type, destructor) {
      this.set_adjusted_ptr(0);
      this.set_type(type);
      this.set_destructor(destructor);
    }
    set_adjusted_ptr(adjustedPtr) {
      (growMemViews(), HEAPU32)[(this.ptr + 16) >> 2] = adjustedPtr;
    }
    get_adjusted_ptr() {
      return (growMemViews(), HEAPU32)[(this.ptr + 16) >> 2];
    }
  }
  var uncaughtExceptionCount = 0;
  var __Unwind_RaiseException = () => {
    assert(
      false,
      "Exception thrown, but exception catching is not enabled. Compile with -sNO_DISABLE_EXCEPTION_CATCHING or -sEXCEPTION_CATCHING_ALLOWED=[..] to catch.",
    );
  };
  var ___cxa_throw = (ptr, type, destructor) => {
    var info = new ExceptionInfo(ptr);
    info.init(type, destructor);
    uncaughtExceptionCount++;
    __Unwind_RaiseException();
  };
  const EBADF = 8;
  const EFBIG = 22;
  const EINVAL = 28;
  const ENOSYS = 52;
  const ENOTTY = 59;
  var ERRNO_CODES = {
    EPERM: 63,
    ENOENT: 44,
    ESRCH: 71,
    EINTR: 27,
    EIO: 29,
    ENXIO: 60,
    E2BIG: 1,
    ENOEXEC: 45,
    EBADF: 8,
    ECHILD: 12,
    EAGAIN: 6,
    EWOULDBLOCK: 6,
    ENOMEM: 48,
    EACCES: 2,
    EFAULT: 21,
    ENOTBLK: 105,
    EBUSY: 10,
    EEXIST: 20,
    EXDEV: 75,
    ENODEV: 43,
    ENOTDIR: 54,
    EISDIR: 31,
    EINVAL: 28,
    ENFILE: 41,
    EMFILE: 33,
    ENOTTY: 59,
    ETXTBSY: 74,
    EFBIG: 22,
    ENOSPC: 51,
    ESPIPE: 70,
    EROFS: 69,
    EMLINK: 34,
    EPIPE: 64,
    EDOM: 18,
    ERANGE: 68,
    ENOMSG: 49,
    EIDRM: 24,
    ECHRNG: 106,
    EL2NSYNC: 156,
    EL3HLT: 107,
    EL3RST: 108,
    ELNRNG: 109,
    EUNATCH: 110,
    ENOCSI: 111,
    EL2HLT: 112,
    EDEADLK: 16,
    ENOLCK: 46,
    EBADE: 113,
    EBADR: 114,
    EXFULL: 115,
    ENOANO: 104,
    EBADRQC: 103,
    EBADSLT: 102,
    EDEADLOCK: 16,
    EBFONT: 101,
    ENOSTR: 100,
    ENODATA: 116,
    ETIME: 117,
    ENOSR: 118,
    ENONET: 119,
    ENOPKG: 120,
    EREMOTE: 121,
    ENOLINK: 47,
    EADV: 122,
    ESRMNT: 123,
    ECOMM: 124,
    EPROTO: 65,
    EMULTIHOP: 36,
    EDOTDOT: 125,
    EBADMSG: 9,
    ENOTUNIQ: 126,
    EBADFD: 127,
    EREMCHG: 128,
    ELIBACC: 129,
    ELIBBAD: 130,
    ELIBSCN: 131,
    ELIBMAX: 132,
    ELIBEXEC: 133,
    ENOSYS: 52,
    ENOTEMPTY: 55,
    ENAMETOOLONG: 37,
    ELOOP: 32,
    EOPNOTSUPP: 138,
    EPFNOSUPPORT: 139,
    ECONNRESET: 15,
    ENOBUFS: 42,
    EAFNOSUPPORT: 5,
    EPROTOTYPE: 67,
    ENOTSOCK: 57,
    ENOPROTOOPT: 50,
    ESHUTDOWN: 140,
    ECONNREFUSED: 14,
    EADDRINUSE: 3,
    ECONNABORTED: 13,
    ENETUNREACH: 40,
    ENETDOWN: 38,
    ETIMEDOUT: 73,
    EHOSTDOWN: 142,
    EHOSTUNREACH: 23,
    EINPROGRESS: 26,
    EALREADY: 7,
    EDESTADDRREQ: 17,
    EMSGSIZE: 35,
    EPROTONOSUPPORT: 66,
    ESOCKTNOSUPPORT: 137,
    EADDRNOTAVAIL: 4,
    ENETRESET: 39,
    EISCONN: 30,
    ENOTCONN: 53,
    ETOOMANYREFS: 141,
    EUSERS: 136,
    EDQUOT: 19,
    ESTALE: 72,
    ENOTSUP: 138,
    ENOMEDIUM: 148,
    EILSEQ: 25,
    EOVERFLOW: 61,
    ECANCELED: 11,
    ENOTRECOVERABLE: 56,
    EOWNERDEAD: 62,
    ESTRPIPE: 135,
  };
  const FS_MAX_OPEN_FDS = 4096;
  var FS_createDataFile = (...args) => FS.createDataFile(...args);
  var preloadPlugins = [];
  var FS_handledByPreloadPlugin = async (byteArray, fullname) => {
    if (typeof Browser !== "undefined") Browser.init();
    for (var plugin of preloadPlugins) {
      if (plugin["canHandle"](fullname)) {
        assert(
          plugin["handle"].constructor.name === "AsyncFunction",
          "Filesystem plugin handlers must be async functions (See #24914)",
        );
        return plugin["handle"](byteArray, fullname);
      }
    }
    return byteArray;
  };
  var PATH = {
    isAbs: (path) => path.charAt(0) === "/",
    splitPath: (filename) =>
      /^(\/?|)([\s\S]*?)((?:\.{1,2}|[^\/]+?|)(\.[^.\/]*|))(?:[\/]*)$/
        .exec(filename)
        .slice(1),
    normalizeArray: (parts, allowAboveRoot) => {
      var up = 0;
      for (var i = parts.length - 1; i >= 0; i--) {
        var last = parts[i];
        if (last === ".") parts.splice(i, 1);
        else if (last === "..") {
          parts.splice(i, 1);
          up++;
        } else if (up) {
          parts.splice(i, 1);
          up--;
        }
      }
      if (allowAboveRoot) { for (; up; up--) parts.unshift(".."); }
      return parts;
    },
    normalize: (path) => {
      var isAbsolute = PATH.isAbs(path),
        trailingSlash = path.slice(-1) === "/";
      path = PATH.normalizeArray(
        path.split("/").filter((p) => !!p),
        !isAbsolute,
      ).join("/");
      if (!path && !isAbsolute) path = ".";
      if (path && trailingSlash) path += "/";
      return (isAbsolute ? "/" : "") + path;
    },
    dirname: (path) => {
      var result = PATH.splitPath(path),
        root = result[0],
        dir = result[1];
      if (!root && !dir) return ".";
      if (dir) dir = dir.slice(0, -1);
      return root + dir;
    },
    basename: (path) => path && path.match(/([^\/]+|\/)\/*$/)[1],
    join: (...paths) => PATH.normalize(paths.join("/")),
    join2: (l, r) => PATH.normalize(l + "/" + r),
  };
  var PATH_FS = {
    resolve: (...args) => {
      var resolvedPath = "",
        resolvedAbsolute = false;
      for (var i = args.length - 1; i >= -1 && !resolvedAbsolute; i--) {
        var path = i >= 0 ? args[i] : FS.cwd();
        if (typeof path !== "string") {
          throw new TypeError("Arguments to path.resolve must be strings");
        } else if (!path) return "";
        resolvedPath = path + "/" + resolvedPath;
        resolvedAbsolute = PATH.isAbs(path);
      }
      resolvedPath = PATH.normalizeArray(
        resolvedPath.split("/").filter((p) => !!p),
        !resolvedAbsolute,
      ).join("/");
      return (resolvedAbsolute ? "/" : "") + resolvedPath || ".";
    },
    relative: (from, to) => {
      from = PATH_FS.resolve(from).slice(1);
      to = PATH_FS.resolve(to).slice(1);
      function trim(arr) {
        var start = 0;
        for (; start < arr.length; start++) if (arr[start] !== "") break;
        var end = arr.length - 1;
        for (; end >= 0; end--) if (arr[end] !== "") break;
        if (start > end) return [];
        return arr.slice(start, end - start + 1);
      }
      var fromParts = trim(from.split("/"));
      var toParts = trim(to.split("/"));
      var length = Math.min(fromParts.length, toParts.length);
      var samePartsLength = length;
      for (var i = 0; i < length; i++) {
        if (fromParts[i] !== toParts[i]) {
          samePartsLength = i;
          break;
        }
      }
      var outputParts = [];
      for (i = samePartsLength; i < fromParts.length; i++) {
        outputParts.push("..");
      }
      outputParts = outputParts.concat(toParts.slice(samePartsLength));
      return outputParts.join("/");
    },
  };
  var asyncLoad = async (url) => {
    var arrayBuffer = await readAsync(url);
    assert(arrayBuffer, `Loading data file "${url}" failed (no arrayBuffer).`);
    return new Uint8Array(arrayBuffer);
  };
  var getUniqueRunDependency = (id) => {
    var orig = id;
    while (1) {
      if (!runDependencyTracking[id]) return id;
      id = orig + Math.random();
    }
  };
  var FS_preloadFile = async (
    parent,
    name,
    url,
    canRead,
    canWrite,
    dontCreateFile,
    canOwn,
    preFinish,
  ) => {
    var fullname = name ? PATH_FS.resolve(PATH.join2(parent, name)) : parent;
    var dep = getUniqueRunDependency(`cp ${fullname}`);
    addRunDependency(dep);
    try {
      var byteArray = url;
      if (typeof url === "string") byteArray = await asyncLoad(url);
      byteArray = await FS_handledByPreloadPlugin(byteArray, fullname);
      preFinish?.();
      if (!dontCreateFile) {
        FS_createDataFile(parent, name, byteArray, canRead, canWrite, canOwn);
      }
    } finally {
      removeRunDependency(dep);
    }
  };
  var lengthBytesUTF8 = (str) => {
    var len = 0;
    for (var i = 0; i < str.length; ++i) {
      var u = str.codePointAt(i);
      if (u <= 127) len++;
      else if (u <= 2047) len += 2;
      else if (u <= 65535) len += 3;
      else {
        len += 4;
        i++;
      }
    }
    return len;
  };
  var stringToUTF8Array = (str, heap, outIdx, maxBytesToWrite) => {
    assert(
      typeof str === "string",
      `stringToUTF8Array expects a string (got ${typeof str})`,
    );
    if (!(maxBytesToWrite > 0)) return 0;
    var startIdx = outIdx;
    var endIdx = outIdx + maxBytesToWrite - 1;
    for (var i = 0; i < str.length; ++i) {
      var u = str.codePointAt(i);
      if (u <= 127) {
        if (outIdx >= endIdx) break;
        heap[outIdx++] = u;
      } else if (u <= 2047) {
        if (outIdx + 1 >= endIdx) break;
        heap[outIdx++] = 192 | (u >> 6);
        heap[outIdx++] = 128 | (u & 63);
      } else if (u <= 65535) {
        if (outIdx + 2 >= endIdx) break;
        heap[outIdx++] = 224 | (u >> 12);
        heap[outIdx++] = 128 | ((u >> 6) & 63);
        heap[outIdx++] = 128 | (u & 63);
      } else {
        if (outIdx + 3 >= endIdx) break;
        if (u > 1114111) {
          warnOnce(
            `Invalid Unicode code point ${
              ptrToString(u)
            } encountered when serializing a JS string to a UTF-8 string in wasm memory! (Valid unicode code points should be in range 0-0x10FFFF).`,
          );
        }
        heap[outIdx++] = 240 | (u >> 18);
        heap[outIdx++] = 128 | ((u >> 12) & 63);
        heap[outIdx++] = 128 | ((u >> 6) & 63);
        heap[outIdx++] = 128 | (u & 63);
        i++;
      }
    }
    heap[outIdx] = 0;
    return outIdx - startIdx;
  };
  var intArrayFromString = (stringy, dontAddNull, length) => {
    var len = length > 0 ? length : lengthBytesUTF8(stringy) + 1;
    var u8array = new Array(len);
    var numBytesWritten = stringToUTF8Array(
      stringy,
      u8array,
      0,
      u8array.length,
    );
    if (dontAddNull) u8array.length = numBytesWritten;
    return u8array;
  };
  var FS_fileDataToTypedArray = (data) => {
    if (typeof data === "string") data = intArrayFromString(data, true);
    if (!data.subarray) data = new Uint8Array(data);
    return data;
  };
  var FS_getMode = (canRead, canWrite) => {
    var mode = 0;
    if (canRead) mode |= 365;
    if (canWrite) mode |= 146;
    return mode;
  };
  const O_APPEND = 1024;
  const O_CREAT = 64;
  var FS_modeStringToFlags = (str) => {
    if (typeof str !== "string") return str;
    var flagModes = {
      r: 0,
      "r+": 2,
      w: 513 | O_CREAT,
      "w+": 514 | O_CREAT,
      a: O_APPEND | O_CREAT | 1,
      "a+": O_APPEND | O_CREAT | 2,
    };
    var flags = flagModes[str];
    if (typeof flags === "undefined") {
      throw new Error(`Unknown file open mode: ${str}`);
    }
    return flags;
  };
  var alignMemory = (size, alignment) => {
    assert(alignment, "alignment argument is required");
    return Math.ceil(size / alignment) * alignment;
  };
  var zeroMemory = (ptr, size) => (growMemViews(), HEAPU8).fill(0, ptr, ptr + size);
  var mmapAlloc = (size) => {
    size = alignMemory(size, 65536);
    var ptr = _emscripten_builtin_memalign(65536, size);
    if (ptr) zeroMemory(ptr, size);
    return ptr;
  };
  var MEMFS = {
    ops_table: null,
    mount(mount) {
      return MEMFS.createNode(null, "/", 16895, 0);
    },
    createNode(parent, name, mode, dev) {
      if (FS.isBlkdev(mode) || FS.isFIFO(mode)) throw new FS.ErrnoError(63);
      MEMFS.ops_table ||= {
        dir: {
          node: {
            getattr: MEMFS.node_ops.getattr,
            setattr: MEMFS.node_ops.setattr,
            lookup: MEMFS.node_ops.lookup,
            mknod: MEMFS.node_ops.mknod,
            rename: MEMFS.node_ops.rename,
            unlink: MEMFS.node_ops.unlink,
            rmdir: MEMFS.node_ops.rmdir,
            readdir: MEMFS.node_ops.readdir,
            symlink: MEMFS.node_ops.symlink,
          },
          stream: { llseek: MEMFS.stream_ops.llseek },
        },
        file: {
          node: {
            getattr: MEMFS.node_ops.getattr,
            setattr: MEMFS.node_ops.setattr,
          },
          stream: {
            llseek: MEMFS.stream_ops.llseek,
            read: MEMFS.stream_ops.read,
            write: MEMFS.stream_ops.write,
            mmap: MEMFS.stream_ops.mmap,
            msync: MEMFS.stream_ops.msync,
          },
        },
        link: {
          node: {
            getattr: MEMFS.node_ops.getattr,
            setattr: MEMFS.node_ops.setattr,
            readlink: MEMFS.node_ops.readlink,
          },
          stream: {},
        },
        chrdev: {
          node: {
            getattr: MEMFS.node_ops.getattr,
            setattr: MEMFS.node_ops.setattr,
          },
          stream: FS.chrdev_stream_ops,
        },
      };
      var node = FS.createNode(parent, name, mode, dev);
      if (FS.isDir(node.mode)) {
        node.node_ops = MEMFS.ops_table.dir.node;
        node.stream_ops = MEMFS.ops_table.dir.stream;
        node.contents = {};
      } else if (FS.isFile(node.mode)) {
        node.node_ops = MEMFS.ops_table.file.node;
        node.stream_ops = MEMFS.ops_table.file.stream;
        node.usedBytes = 0;
        node.contents = MEMFS.emptyFileContents ??= new Uint8Array(0);
      } else if (FS.isLink(node.mode)) {
        node.node_ops = MEMFS.ops_table.link.node;
        node.stream_ops = MEMFS.ops_table.link.stream;
      } else if (FS.isChrdev(node.mode)) {
        node.node_ops = MEMFS.ops_table.chrdev.node;
        node.stream_ops = MEMFS.ops_table.chrdev.stream;
      }
      node.atime = node.mtime = node.ctime = Date.now();
      if (parent) {
        parent.contents[name] = node;
        parent.atime = parent.mtime = parent.ctime = node.atime;
      }
      return node;
    },
    getFileDataAsTypedArray(node) {
      assert(
        FS.isFile(node.mode),
        "getFileDataAsTypedArray called on non-file",
      );
      return node.contents.subarray(0, node.usedBytes);
    },
    expandFileStorage(node, newCapacity) {
      var prevCapacity = node.contents.length;
      if (prevCapacity >= newCapacity) return;
      newCapacity = Math.max(
        newCapacity,
        (prevCapacity * (prevCapacity < 1048576 ? 2 : 1.125)) >>> 0,
      );
      if (prevCapacity) newCapacity = Math.max(newCapacity, 256);
      var oldContents = MEMFS.getFileDataAsTypedArray(node);
      node.contents = new Uint8Array(newCapacity);
      node.contents.set(oldContents);
    },
    resizeFileStorage(node, newSize) {
      if (node.usedBytes == newSize) return;
      var oldContents = node.contents;
      node.contents = new Uint8Array(newSize);
      node.contents.set(
        oldContents.subarray(0, Math.min(newSize, node.usedBytes)),
      );
      node.usedBytes = newSize;
    },
    node_ops: {
      getattr(node) {
        var attr = {};
        attr.dev = FS.isChrdev(node.mode) ? node.id : 1;
        attr.ino = node.id;
        attr.mode = node.mode;
        attr.nlink = 1;
        attr.uid = 0;
        attr.gid = 0;
        attr.rdev = node.rdev;
        if (FS.isDir(node.mode)) attr.size = 4096;
        else if (FS.isFile(node.mode)) attr.size = node.usedBytes;
        else if (FS.isLink(node.mode)) attr.size = node.link.length;
        else attr.size = 0;
        attr.atime = new Date(node.atime);
        attr.mtime = new Date(node.mtime);
        attr.ctime = new Date(node.ctime);
        attr.blksize = 4096;
        attr.blocks = Math.ceil(attr.size / attr.blksize);
        return attr;
      },
      setattr(node, attr) {
        for (const key of ["mode", "atime", "mtime", "ctime"]) {
          if (attr[key] != null) node[key] = attr[key];
        }
        if (attr.size !== void 0) MEMFS.resizeFileStorage(node, attr.size);
      },
      lookup(parent, name) {
        throw new FS.ErrnoError(44);
      },
      mknod(parent, name, mode, dev) {
        return MEMFS.createNode(parent, name, mode, dev);
      },
      rename(old_node, new_dir, new_name) {
        var new_node;
        try {
          new_node = FS.lookupNode(new_dir, new_name);
        } catch (e) {}
        if (new_node && FS.isDir(old_node.mode)) {
          for (var i in new_node.contents) throw new FS.ErrnoError(55);
        }
        delete old_node.parent.contents[old_node.name];
        new_dir.contents[new_name] = old_node;
        old_node.name = new_name;
        new_dir.ctime =
          new_dir.mtime =
          old_node.parent.ctime =
          old_node.parent.mtime =
            Date.now();
      },
      unlink(parent, name) {
        delete parent.contents[name];
        parent.ctime = parent.mtime = Date.now();
      },
      rmdir(parent, name) {
        var node = FS.lookupNode(parent, name);
        for (var i in node.contents) throw new FS.ErrnoError(55);
        delete parent.contents[name];
        parent.ctime = parent.mtime = Date.now();
      },
      readdir(node) {
        return [".", "..", ...Object.keys(node.contents)];
      },
      symlink(parent, newname, oldpath) {
        var node = MEMFS.createNode(parent, newname, 41471, 0);
        node.link = oldpath;
        return node;
      },
      readlink(node) {
        if (!FS.isLink(node.mode)) throw new FS.ErrnoError(EINVAL);
        return node.link;
      },
    },
    stream_ops: {
      read(stream, buffer, offset, length, position) {
        var contents = stream.node.contents;
        if (position >= stream.node.usedBytes) return 0;
        var size = Math.min(stream.node.usedBytes - position, length);
        assert(size >= 0);
        buffer.set(contents.subarray(position, position + size), offset);
        return size;
      },
      write(stream, buffer, offset, length, position, canOwn) {
        assert(buffer.subarray, "FS.write expects a TypedArray");
        if (buffer.buffer === (growMemViews(), HEAP8).buffer) canOwn = false;
        if (!length) return 0;
        var node = stream.node;
        node.mtime = node.ctime = Date.now();
        if (canOwn) {
          assert(
            !position,
            "canOwn must imply no weird position inside the file",
          );
          node.contents = buffer.subarray(offset, offset + length);
          node.usedBytes = length;
        } else if (!node.usedBytes && !position) {
          node.contents = buffer.slice(offset, offset + length);
          node.usedBytes = length;
        } else {
          MEMFS.expandFileStorage(node, position + length);
          node.contents.set(buffer.subarray(offset, offset + length), position);
          node.usedBytes = Math.max(node.usedBytes, position + length);
        }
        return length;
      },
      llseek(stream, offset, whence) {
        var position = offset;
        if (whence === 1) position += stream.position;
        else if (whence === 2) {
          if (FS.isFile(stream.node.mode)) position += stream.node.usedBytes;
        }
        if (position < 0) throw new FS.ErrnoError(EINVAL);
        return position;
      },
      mmap(stream, length, position, prot, flags) {
        if (!FS.isFile(stream.node.mode)) throw new FS.ErrnoError(43);
        var ptr;
        var allocated;
        var contents = stream.node.contents;
        if (
          !(flags & 2)
          && contents.buffer === (growMemViews(), HEAP8).buffer
        ) {
          allocated = false;
          ptr = contents.byteOffset;
        } else {
          allocated = true;
          ptr = mmapAlloc(length);
          if (!ptr) throw new FS.ErrnoError(48);
          if (contents) {
            if (position > 0 || position + length < contents.length) {
              if (contents.subarray) {
                contents = contents.subarray(position, position + length);
              } else contents = contents.slice(position, position + length);
            }
            (growMemViews(), HEAP8).set(contents, ptr);
          }
        }
        return { ptr, allocated };
      },
      msync(stream, buffer, offset, length, mmapFlags) {
        MEMFS.stream_ops.write(stream, buffer, 0, length, offset, false);
        return 0;
      },
    },
  };
  const PROT_WRITE = 2;
  const SEEK_SET = 0;
  var FS_stdin_getChar_buffer = [];
  var FS_stdin_getChar = () => {
    if (!FS_stdin_getChar_buffer.length) {
      var result = null;
      if (globalThis.window?.prompt) {
        result = window.prompt("Input: ");
        if (result !== null) result += "\n";
      }
      if (!result) return null;
      FS_stdin_getChar_buffer = intArrayFromString(result, true);
    }
    return FS_stdin_getChar_buffer.shift();
  };
  var TTY = {
    ttys: [],
    init() {},
    shutdown() {},
    register(dev, ops) {
      TTY.ttys[dev] = { input: [], output: [], ops };
      FS.registerDevice(dev, TTY.stream_ops);
    },
    stream_ops: {
      open(stream) {
        var tty = TTY.ttys[stream.node.rdev];
        if (!tty) throw new FS.ErrnoError(43);
        stream.tty = tty;
        stream.seekable = false;
      },
      close(stream) {
        stream.tty.ops.fsync(stream.tty);
      },
      fsync(stream) {
        stream.tty.ops.fsync(stream.tty);
      },
      read(stream, buffer, offset, length, pos) {
        if (!stream.tty || !stream.tty.ops.get_char) {
          throw new FS.ErrnoError(60);
        }
        var bytesRead = 0;
        for (var i = 0; i < length; i++) {
          var result;
          try {
            result = stream.tty.ops.get_char(stream.tty);
          } catch (e) {
            throw new FS.ErrnoError(29);
          }
          if (result === void 0 && !bytesRead) throw new FS.ErrnoError(6);
          if (result === null || result === void 0) break;
          bytesRead++;
          buffer[offset + i] = result;
          if (result === 10) break;
        }
        if (bytesRead) stream.node.atime = Date.now();
        return bytesRead;
      },
      write(stream, buffer, offset, length, pos) {
        if (!stream.tty || !stream.tty.ops.put_char) {
          throw new FS.ErrnoError(60);
        }
        try {
          for (var i = 0; i < length; i++) {
            stream.tty.ops.put_char(stream.tty, buffer[offset + i]);
          }
        } catch (e) {
          throw new FS.ErrnoError(29);
        }
        if (length) stream.node.mtime = stream.node.ctime = Date.now();
        return i;
      },
    },
    default_tty_ops: {
      get_char(tty) {
        return FS_stdin_getChar();
      },
      put_char(tty, val) {
        if (val === null || val === 10) {
          out(UTF8ArrayToString(tty.output));
          tty.output = [];
        } else if (val != 0) tty.output.push(val);
      },
      fsync(tty) {
        if (tty.output?.length > 0) {
          out(UTF8ArrayToString(tty.output));
          tty.output = [];
        }
      },
      ioctl_tcgets(tty) {
        return {
          c_iflag: 25856,
          c_oflag: 5,
          c_cflag: 191,
          c_lflag: 35387,
          c_cc: [
            3,
            28,
            127,
            21,
            4,
            0,
            1,
            0,
            17,
            19,
            26,
            0,
            18,
            15,
            23,
            22,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
          ],
        };
      },
      ioctl_tcsets(tty, optional_actions, data) {
        return 0;
      },
      ioctl_tiocgwinsz(tty) {
        return [24, 80];
      },
    },
    default_tty1_ops: {
      put_char(tty, val) {
        if (val === null || val === 10) {
          err(UTF8ArrayToString(tty.output));
          tty.output = [];
        } else if (val != 0) tty.output.push(val);
      },
      fsync(tty) {
        if (tty.output?.length > 0) {
          err(UTF8ArrayToString(tty.output));
          tty.output = [];
        }
      },
    },
  };
  var initRandomFill = () => (view) => (
    view.set(crypto.getRandomValues(new Uint8Array(view.byteLength))), 0
  );
  var randomFill = (view) => (randomFill = initRandomFill())(view);
  var strError = (errno) => UTF8ToString(_strerror(errno));
  var FS = {
    root: null,
    mounts: [],
    devices: {},
    streams: [],
    nextInode: 1,
    nameTable: [],
    currentPath: "/",
    initialized: false,
    ignorePermissions: true,
    syncFSRequests: 0,
    ErrnoError: class extends Error {
      name = "ErrnoError";
      constructor(errno) {
        super(runtimeInitialized ? strError(errno) : "");
        this.errno = errno;
        for (var key in ERRNO_CODES) {
          if (ERRNO_CODES[key] === errno) {
            this.code = key;
            break;
          }
        }
      }
    },
    FSStream: class {
      shared = {};
      get object() {
        return this.node;
      }
      set object(val) {
        this.node = val;
      }
      get isRead() {
        return (this.flags & 2097155) !== 1;
      }
      get isWrite() {
        return (this.flags & 2097155) !== 0;
      }
      get isAppend() {
        return this.flags & O_APPEND;
      }
      get flags() {
        return this.shared.flags;
      }
      set flags(val) {
        this.shared.flags = val;
      }
      get position() {
        return this.shared.position;
      }
      set position(val) {
        this.shared.position = val;
      }
    },
    FSNode: class {
      node_ops = {};
      stream_ops = {};
      readMode = 365;
      writeMode = 146;
      mounted = null;
      constructor(parent, name, mode, rdev) {
        if (!parent) parent = this;
        this.parent = parent;
        this.mount = parent.mount;
        this.id = FS.nextInode++;
        this.name = name;
        this.mode = mode;
        this.rdev = rdev;
        this.atime = this.mtime = this.ctime = Date.now();
      }
      get read() {
        return (this.mode & this.readMode) === this.readMode;
      }
      set read(val) {
        val ? (this.mode |= this.readMode) : (this.mode &= ~this.readMode);
      }
      get write() {
        return (this.mode & this.writeMode) === this.writeMode;
      }
      set write(val) {
        val ? (this.mode |= this.writeMode) : (this.mode &= ~this.writeMode);
      }
      get isFolder() {
        return FS.isDir(this.mode);
      }
      get isDevice() {
        return FS.isChrdev(this.mode);
      }
      addListener(cb, exclusive = false) {
        var entry = { cb, exclusive };
        var listeners = (this.listeners ??= new Set());
        listeners.add(entry);
        return { listeners, entry };
      }
      notifyListeners(flags) {
        if (!this.listeners) return;
        var excl;
        for (var entry of this.listeners) {
          if (entry.exclusive) (excl ||= []).push(entry);
          else entry.cb(flags);
        }
        if (excl) {
          var i = (this.exclTurn || 0) % excl.length;
          this.exclTurn = i + 1;
          excl[i].cb(flags);
        }
      }
    },
    lookupPath(path, opts = {}) {
      assert(
        !ENVIRONMENT_IS_PTHREAD,
        "FS is only available on the main thread",
      );
      if (!path) throw new FS.ErrnoError(44);
      opts.follow_mount ??= true;
      if (!PATH.isAbs(path)) path = FS.cwd() + "/" + path;
      linkloop: for (var nlinks = 0; nlinks < 40; nlinks++) {
        var parts = path.split("/").filter((p) => !!p);
        var current = FS.root;
        var current_path = "/";
        for (var i = 0; i < parts.length; i++) {
          var islast = i === parts.length - 1;
          if (islast && opts.parent) break;
          if (parts[i] === ".") continue;
          if (parts[i] === "..") {
            current_path = PATH.dirname(current_path);
            if (FS.isRoot(current)) {
              path = current_path + "/" + parts.slice(i + 1).join("/");
              nlinks--;
              continue linkloop;
            } else current = current.parent;
            continue;
          }
          current_path = PATH.join2(current_path, parts[i]);
          try {
            current = FS.lookupNode(current, parts[i]);
          } catch (e) {
            if (e?.errno === 44 && islast && opts.noent_okay) {
              return { path: current_path };
            }
            throw e;
          }
          if (FS.isMountpoint(current) && (!islast || opts.follow_mount)) {
            current = current.mounted.root;
          }
          if (FS.isLink(current.mode) && (!islast || opts.follow)) {
            if (!current.node_ops.readlink) throw new FS.ErrnoError(ENOSYS);
            var link = current.node_ops.readlink(current);
            if (!PATH.isAbs(link)) {
              link = PATH.dirname(current_path) + "/" + link;
            }
            path = link + "/" + parts.slice(i + 1).join("/");
            continue linkloop;
          }
        }
        return { path: current_path, node: current };
      }
      throw new FS.ErrnoError(32);
    },
    getPath(node) {
      var path;
      while (true) {
        if (FS.isRoot(node)) {
          var mount = node.mount.mountpoint;
          if (!path) return mount;
          return mount[mount.length - 1] !== "/"
            ? `${mount}/${path}`
            : mount + path;
        }
        path = path ? `${node.name}/${path}` : node.name;
        node = node.parent;
      }
    },
    hashName(parentid, name) {
      var hash = 0;
      for (var i = 0; i < name.length; i++) {
        hash = ((hash << 5) - hash + name.charCodeAt(i)) | 0;
      }
      return ((parentid + hash) >>> 0) % FS.nameTable.length;
    },
    hashAddNode(node) {
      var hash = FS.hashName(node.parent.id, node.name);
      node.name_next = FS.nameTable[hash];
      FS.nameTable[hash] = node;
    },
    hashRemoveNode(node) {
      var hash = FS.hashName(node.parent.id, node.name);
      if (FS.nameTable[hash] === node) FS.nameTable[hash] = node.name_next;
      else {
        var current = FS.nameTable[hash];
        while (current) {
          if (current.name_next === node) {
            current.name_next = node.name_next;
            break;
          }
          current = current.name_next;
        }
      }
    },
    lookupNode(parent, name) {
      var errCode = FS.mayLookup(parent);
      if (errCode) throw new FS.ErrnoError(errCode);
      var hash = FS.hashName(parent.id, name);
      for (var node = FS.nameTable[hash]; node; node = node.name_next) {
        var nodeName = node.name;
        if (node.parent.id === parent.id && nodeName === name) return node;
      }
      return FS.lookup(parent, name);
    },
    createNode(parent, name, mode, rdev) {
      assert(typeof parent === "object");
      var node = new FS.FSNode(parent, name, mode, rdev);
      FS.hashAddNode(node);
      return node;
    },
    destroyNode(node) {
      FS.hashRemoveNode(node);
    },
    isRoot(node) {
      return node === node.parent;
    },
    isMountpoint(node) {
      return !!node.mounted;
    },
    isFile(mode) {
      return (mode & 61440) === 32768;
    },
    isDir(mode) {
      return (mode & 61440) === 16384;
    },
    isLink(mode) {
      return (mode & 61440) === 40960;
    },
    isChrdev(mode) {
      return (mode & 61440) === 8192;
    },
    isBlkdev(mode) {
      return (mode & 61440) === 24576;
    },
    isFIFO(mode) {
      return (mode & 61440) === 4096;
    },
    isSocket(mode) {
      return (mode & 49152) === 49152;
    },
    flagsToPermissionString(flag) {
      var perms = ["r", "w", "rw"][flag & 3];
      if (flag & 512) perms += "w";
      return perms;
    },
    nodePermissions(node, perms) {
      if (FS.ignorePermissions) return 0;
      if (perms.includes("r") && !(node.mode & 292)) return 2;
      if (perms.includes("w") && !(node.mode & 146)) return 2;
      if (perms.includes("x") && !(node.mode & 73)) return 2;
      return 0;
    },
    mayLookup(dir) {
      if (!FS.isDir(dir.mode)) return 54;
      var errCode = FS.nodePermissions(dir, "x");
      if (errCode) return errCode;
      if (!dir.node_ops.lookup) return 2;
      return 0;
    },
    mayCreate(dir, name) {
      if (!FS.isDir(dir.mode)) return 54;
      try {
        FS.lookupNode(dir, name);
        return 20;
      } catch (e) {}
      return FS.nodePermissions(dir, "wx");
    },
    mayDelete(dir, name, isdir) {
      var node;
      try {
        node = FS.lookupNode(dir, name);
      } catch (e) {
        return e.errno;
      }
      var errCode = FS.nodePermissions(dir, "wx");
      if (errCode) return errCode;
      if (isdir) {
        if (!FS.isDir(node.mode)) return 54;
        if (FS.isRoot(node) || FS.getPath(node) === FS.cwd()) return 10;
      } else if (FS.isDir(node.mode)) return 31;
      return 0;
    },
    mayOpen(node, flags) {
      if (!node) return 44;
      if (FS.isLink(node.mode)) return 32;
      var mode = FS.flagsToPermissionString(flags);
      if (FS.isDir(node.mode)) {
        if (mode !== "r" || flags & (512 | O_CREAT)) return 31;
      }
      return FS.nodePermissions(node, mode);
    },
    checkOpExists(op, err) {
      if (!op) throw new FS.ErrnoError(err);
      return op;
    },
    nextfd() {
      for (var fd = 0; fd <= FS_MAX_OPEN_FDS; fd++) {
        if (!FS.streams[fd]) return fd;
      }
      throw new FS.ErrnoError(33);
    },
    getStreamChecked(fd) {
      var stream = FS.getStream(fd);
      if (!stream) throw new FS.ErrnoError(EBADF);
      return stream;
    },
    getStream: (fd) => FS.streams[fd],
    createStream(stream, fd = -1) {
      assert(fd >= -1);
      stream = Object.assign(new FS.FSStream(), stream);
      if (fd == -1) fd = FS.nextfd();
      stream.fd = fd;
      FS.streams[fd] = stream;
      return stream;
    },
    closeStream(fd) {
      FS.streams[fd] = null;
    },
    dupStream(origStream, fd = -1) {
      var stream = FS.createStream(origStream, fd);
      stream.stream_ops?.dup?.(stream);
      return stream;
    },
    doSetAttr(stream, node, attr) {
      var setattr = stream?.stream_ops.setattr;
      var arg = setattr ? stream : node;
      setattr ??= node.node_ops.setattr;
      FS.checkOpExists(setattr, 63);
      try {
        setattr(arg, attr);
      } catch (e) {
        if (e instanceof RangeError) throw new FS.ErrnoError(EFBIG);
        throw e;
      }
    },
    chrdev_stream_ops: {
      open(stream) {
        var device = FS.getDevice(stream.node.rdev);
        stream.stream_ops = device.stream_ops;
        stream.stream_ops.open?.(stream);
      },
      llseek() {
        throw new FS.ErrnoError(70);
      },
    },
    major: (dev) => dev >> 8,
    minor: (dev) => dev & 255,
    makedev: (ma, mi) => (ma << 8) | mi,
    registerDevice(dev, ops) {
      FS.devices[dev] = { stream_ops: ops };
    },
    getDevice: (dev) => FS.devices[dev],
    getMounts(mount) {
      var mounts = [];
      var check = [mount];
      while (check.length) {
        var m = check.pop();
        mounts.push(m);
        check.push(...m.mounts);
      }
      return mounts;
    },
    syncfs(populate, callback) {
      if (typeof populate === "function") {
        callback = populate;
        populate = false;
      }
      FS.syncFSRequests++;
      if (FS.syncFSRequests > 1) {
        err(
          `warning: ${FS.syncFSRequests} FS.syncfs operations in flight at once, probably just doing extra work`,
        );
      }
      var mounts = FS.getMounts(FS.root.mount);
      var completed = 0;
      function doCallback(errCode) {
        assert(FS.syncFSRequests > 0);
        FS.syncFSRequests--;
        return callback(errCode);
      }
      function done(errCode) {
        if (errCode) {
          if (!done.errored) {
            done.errored = true;
            return doCallback(errCode);
          }
          return;
        }
        if (++completed >= mounts.length) doCallback(null);
      }
      for (var mount of mounts) {
        if (mount.type.syncfs) mount.type.syncfs(mount, populate, done);
        else done(null);
      }
    },
    mount(type, opts, mountpoint) {
      if (typeof type === "string") throw type;
      var root = mountpoint === "/";
      var pseudo = !mountpoint;
      var node;
      if (root && FS.root) throw new FS.ErrnoError(10);
      else if (!root && !pseudo) {
        var lookup = FS.lookupPath(mountpoint, { follow_mount: false });
        mountpoint = lookup.path;
        node = lookup.node;
        if (FS.isMountpoint(node)) throw new FS.ErrnoError(10);
        if (!FS.isDir(node.mode)) throw new FS.ErrnoError(54);
      }
      var mount = { type, opts, mountpoint, mounts: [] };
      var mountRoot = type.mount(mount);
      mountRoot.mount = mount;
      mount.root = mountRoot;
      if (root) FS.root = mountRoot;
      else if (node) {
        node.mounted = mount;
        if (node.mount) node.mount.mounts.push(mount);
      }
      return mountRoot;
    },
    unmount(mountpoint) {
      var lookup = FS.lookupPath(mountpoint, { follow_mount: false });
      if (!FS.isMountpoint(lookup.node)) throw new FS.ErrnoError(EINVAL);
      var node = lookup.node;
      var mount = node.mounted;
      var mounts = FS.getMounts(mount);
      for (var [hash, current] of Object.entries(FS.nameTable)) {
        while (current) {
          var next = current.name_next;
          if (mounts.includes(current.mount)) FS.destroyNode(current);
          current = next;
        }
      }
      node.mounted = null;
      var idx = node.mount.mounts.indexOf(mount);
      assert(idx !== -1);
      node.mount.mounts.splice(idx, 1);
    },
    lookup(parent, name) {
      return parent.node_ops.lookup(parent, name);
    },
    mknod(path, mode, dev) {
      var lookup = FS.lookupPath(path, { parent: true });
      var parent = lookup.node;
      var name = PATH.basename(path);
      if (!name) throw new FS.ErrnoError(EINVAL);
      if (name === "." || name === "..") throw new FS.ErrnoError(20);
      var errCode = FS.mayCreate(parent, name);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!parent.node_ops.mknod) throw new FS.ErrnoError(63);
      return parent.node_ops.mknod(parent, name, mode, dev);
    },
    statfs(path) {
      return FS.statfsNode(FS.lookupPath(path, { follow: true }).node);
    },
    statfsStream(stream) {
      return FS.statfsNode(stream.node);
    },
    statfsNode(node) {
      var rtn = {
        bsize: 4096,
        frsize: 4096,
        blocks: 1e6,
        bfree: 5e5,
        bavail: 5e5,
        files: FS.nextInode,
        ffree: FS.nextInode - 1,
        fsid: 42,
        flags: 2,
        namelen: 255,
      };
      if (node.node_ops.statfs) {
        Object.assign(rtn, node.node_ops.statfs(node.mount.opts.root));
      }
      return rtn;
    },
    create(path, mode = 438) {
      mode &= 4095;
      mode |= 32768;
      return FS.mknod(path, mode, 0);
    },
    mkdir(path, mode = 511) {
      mode &= 1023;
      mode |= 16384;
      return FS.mknod(path, mode, 0);
    },
    mkdirTree(path, mode = 511) {
      var dirs = path.split("/");
      var d = "";
      for (var dir of dirs) {
        if (!dir) continue;
        if (d || PATH.isAbs(path)) d += "/";
        d += dir;
        try {
          FS.mkdir(d, mode);
        } catch (e) {
          if (e.errno != 20) throw e;
        }
      }
    },
    mkdev(path, mode, dev) {
      if (typeof dev === "undefined") {
        dev = mode;
        mode = 438;
      }
      mode |= 8192;
      return FS.mknod(path, mode, dev);
    },
    symlink(oldpath, newpath) {
      if (!PATH_FS.resolve(oldpath)) throw new FS.ErrnoError(44);
      var lookup = FS.lookupPath(newpath, { parent: true });
      var parent = lookup.node;
      if (!parent) throw new FS.ErrnoError(44);
      var newname = PATH.basename(newpath);
      var errCode = FS.mayCreate(parent, newname);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!parent.node_ops.symlink) throw new FS.ErrnoError(63);
      return parent.node_ops.symlink(parent, newname, oldpath);
    },
    link(oldpath, newpath, flags) {
      var lookup = FS.lookupPath(newpath, { parent: true });
      var parent = lookup.node;
      if (!parent) throw new FS.ErrnoError(44);
      var newname = PATH.basename(newpath);
      var errCode = FS.mayCreate(parent, newname);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!parent.node_ops.link) throw new FS.ErrnoError(34);
      return parent.node_ops.link(parent, newname, oldpath, flags);
    },
    rename(old_path, new_path) {
      var old_dirname = PATH.dirname(old_path);
      var new_dirname = PATH.dirname(new_path);
      var old_name = PATH.basename(old_path);
      var new_name = PATH.basename(new_path);
      var lookup, old_dir, new_dir;
      lookup = FS.lookupPath(old_path, { parent: true });
      old_dir = lookup.node;
      lookup = FS.lookupPath(new_path, { parent: true });
      new_dir = lookup.node;
      if (!old_dir || !new_dir) throw new FS.ErrnoError(44);
      if (old_dir.mount !== new_dir.mount) throw new FS.ErrnoError(75);
      var old_node = FS.lookupNode(old_dir, old_name);
      var relative = PATH_FS.relative(old_path, new_dirname);
      if (relative.charAt(0) !== ".") throw new FS.ErrnoError(EINVAL);
      relative = PATH_FS.relative(new_path, old_dirname);
      if (relative.charAt(0) !== ".") throw new FS.ErrnoError(55);
      var new_node;
      try {
        new_node = FS.lookupNode(new_dir, new_name);
      } catch (e) {}
      if (old_node === new_node) return;
      var isdir = FS.isDir(old_node.mode);
      var errCode = FS.mayDelete(old_dir, old_name, isdir);
      if (errCode) throw new FS.ErrnoError(errCode);
      errCode = new_node
        ? FS.mayDelete(new_dir, new_name, isdir)
        : FS.mayCreate(new_dir, new_name);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!old_dir.node_ops.rename) throw new FS.ErrnoError(63);
      if (FS.isMountpoint(old_node) || (new_node && FS.isMountpoint(new_node))) {
        throw new FS.ErrnoError(10);
      }
      if (new_dir !== old_dir) {
        errCode = FS.nodePermissions(old_dir, "w");
        if (errCode) throw new FS.ErrnoError(errCode);
      }
      FS.hashRemoveNode(old_node);
      try {
        old_dir.node_ops.rename(old_node, new_dir, new_name);
        if (new_node) FS.hashRemoveNode(new_node);
        old_node.parent = new_dir;
      } catch (e) {
        throw e;
      } finally {
        FS.hashAddNode(old_node);
      }
    },
    rmdir(path) {
      var lookup = FS.lookupPath(path, { parent: true });
      var parent = lookup.node;
      var name = PATH.basename(path);
      var node = FS.lookupNode(parent, name);
      var errCode = FS.mayDelete(parent, name, true);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!parent.node_ops.rmdir) throw new FS.ErrnoError(63);
      if (FS.isMountpoint(node)) throw new FS.ErrnoError(10);
      parent.node_ops.rmdir(parent, name);
      FS.destroyNode(node);
    },
    readdir(path) {
      var lookup = FS.lookupPath(path, { follow: true });
      var node = lookup.node;
      var readdir = FS.checkOpExists(node.node_ops.readdir, 54);
      return readdir(node);
    },
    unlink(path) {
      var lookup = FS.lookupPath(path, { parent: true });
      var parent = lookup.node;
      if (!parent) throw new FS.ErrnoError(44);
      var name = PATH.basename(path);
      var node = FS.lookupNode(parent, name);
      var errCode = FS.mayDelete(parent, name, false);
      if (errCode) throw new FS.ErrnoError(errCode);
      if (!parent.node_ops.unlink) throw new FS.ErrnoError(63);
      if (FS.isMountpoint(node)) throw new FS.ErrnoError(10);
      parent.node_ops.unlink(parent, name);
      FS.destroyNode(node);
    },
    readlink(path) {
      var lookup = FS.lookupPath(path);
      var link = lookup.node;
      if (!link) throw new FS.ErrnoError(44);
      if (!link.node_ops.readlink) throw new FS.ErrnoError(EINVAL);
      return link.node_ops.readlink(link);
    },
    stat(path, dontFollow = false) {
      var lookup = FS.lookupPath(path, { follow: !dontFollow });
      var node = lookup.node;
      var getattr = FS.checkOpExists(node.node_ops.getattr, 63);
      return getattr(node);
    },
    fstat(fd) {
      var stream = FS.getStreamChecked(fd);
      var node = stream.node;
      var getattr = stream.stream_ops.getattr;
      var arg = getattr ? stream : node;
      getattr ??= node.node_ops.getattr;
      FS.checkOpExists(getattr, 63);
      return getattr(arg);
    },
    lstat(path) {
      return FS.stat(path, true);
    },
    doChmod(stream, node, mode, dontFollow = false) {
      FS.doSetAttr(stream, node, {
        mode: (mode & 4095) | (node.mode & -4096),
        ctime: Date.now(),
        dontFollow,
      });
    },
    chmod(path, mode, dontFollow = false) {
      var node;
      if (typeof path === "string") {
        var lookup = FS.lookupPath(path, { follow: !dontFollow });
        node = lookup.node;
      } else node = path;
      FS.doChmod(null, node, mode, dontFollow);
    },
    lchmod(path, mode) {
      FS.chmod(path, mode, true);
    },
    fchmod(fd, mode) {
      var stream = FS.getStreamChecked(fd);
      FS.doChmod(stream, stream.node, mode, false);
    },
    doChown(stream, node, dontFollow = false) {
      FS.doSetAttr(stream, node, { timestamp: Date.now(), dontFollow });
    },
    chown(path, uid, gid, dontFollow = false) {
      var node;
      if (typeof path === "string") {
        var lookup = FS.lookupPath(path, { follow: !dontFollow });
        node = lookup.node;
      } else node = path;
      FS.doChown(null, node, dontFollow);
    },
    lchown(path, uid, gid) {
      FS.chown(path, uid, gid, true);
    },
    fchown(fd, uid, gid) {
      var stream = FS.getStreamChecked(fd);
      FS.doChown(stream, stream.node, false);
    },
    doTruncate(stream, node, len) {
      if (FS.isDir(node.mode)) throw new FS.ErrnoError(31);
      if (!FS.isFile(node.mode)) throw new FS.ErrnoError(EINVAL);
      var errCode = FS.nodePermissions(node, "w");
      if (errCode) throw new FS.ErrnoError(errCode);
      FS.doSetAttr(stream, node, { size: len, timestamp: Date.now() });
    },
    truncate(path, len) {
      if (len < 0) throw new FS.ErrnoError(EINVAL);
      var node;
      if (typeof path === "string") {
        var lookup = FS.lookupPath(path, { follow: true });
        node = lookup.node;
      } else node = path;
      FS.doTruncate(null, node, len);
    },
    ftruncate(fd, len) {
      var stream = FS.getStreamChecked(fd);
      if (len < 0 || (stream.flags & 2097155) === 0) {
        throw new FS.ErrnoError(EINVAL);
      }
      FS.doTruncate(stream, stream.node, len);
    },
    utime(path, atime, mtime, dontFollow = false) {
      var lookup = FS.lookupPath(path, { follow: !dontFollow });
      FS.doSetAttr(null, lookup.node, { atime, mtime, dontFollow });
    },
    open(path, flags, mode = 438) {
      if (path === "") throw new FS.ErrnoError(44);
      flags = FS_modeStringToFlags(flags);
      if (flags & O_CREAT) mode = (mode & 4095) | 32768;
      else mode = 0;
      var node;
      var isDirPath;
      if (typeof path === "object") node = path;
      else {
        isDirPath = path.endsWith("/");
        var lookup = FS.lookupPath(path, {
          follow: !(flags & 131072),
          noent_okay: true,
        });
        node = lookup.node;
        path = lookup.path;
      }
      var created = false;
      if (flags & O_CREAT) {
        if (node) {
          if (flags & 128) throw new FS.ErrnoError(20);
        } else if (isDirPath) throw new FS.ErrnoError(31);
        else {
          node = FS.mknod(path, mode | 511, 0);
          created = true;
        }
      }
      if (!node) throw new FS.ErrnoError(44);
      if (FS.isChrdev(node.mode)) flags &= -513;
      if (flags & 65536 && !FS.isDir(node.mode)) throw new FS.ErrnoError(54);
      if (!created) {
        var errCode = FS.mayOpen(node, flags);
        if (errCode) throw new FS.ErrnoError(errCode);
      }
      if (flags & 512 && !created) FS.truncate(node, 0);
      flags &= -131713;
      var stream = FS.createStream({
        node,
        path: FS.getPath(node),
        flags,
        seekable: true,
        position: 0,
        stream_ops: node.stream_ops,
        ungotten: [],
        error: false,
      });
      if (stream.stream_ops.open) stream.stream_ops.open(stream);
      if (created) FS.chmod(node, mode & 511);
      return stream;
    },
    close(stream) {
      if (FS.isClosed(stream)) throw new FS.ErrnoError(EBADF);
      if (stream.getdents) stream.getdents = null;
      stream.node?.notifyListeners(32);
      try {
        if (stream.stream_ops.close) stream.stream_ops.close(stream);
      } catch (e) {
        throw e;
      } finally {
        FS.closeStream(stream.fd);
      }
      stream.fd = null;
    },
    isClosed(stream) {
      return stream.fd === null;
    },
    llseek(stream, offset, whence) {
      if (FS.isClosed(stream)) throw new FS.ErrnoError(EBADF);
      if (!stream.seekable || !stream.stream_ops.llseek) {
        throw new FS.ErrnoError(70);
      }
      if (whence != SEEK_SET && whence != 1 && whence != 2) {
        throw new FS.ErrnoError(EINVAL);
      }
      stream.position = stream.stream_ops.llseek(stream, offset, whence);
      stream.ungotten = [];
      return stream.position;
    },
    read(stream, buffer, offset, length, position) {
      assert(offset >= 0);
      if (length < 0 || position < 0) throw new FS.ErrnoError(EINVAL);
      if (FS.isClosed(stream)) throw new FS.ErrnoError(EBADF);
      if ((stream.flags & 2097155) === 1) throw new FS.ErrnoError(EBADF);
      if (FS.isDir(stream.node.mode)) throw new FS.ErrnoError(31);
      if (!stream.stream_ops.read) throw new FS.ErrnoError(EINVAL);
      var seeking = typeof position !== "undefined";
      if (!seeking) position = stream.position;
      else if (!stream.seekable) throw new FS.ErrnoError(70);
      var bytesRead = stream.stream_ops.read(
        stream,
        buffer,
        offset,
        length,
        position,
      );
      if (!seeking) stream.position += bytesRead;
      return bytesRead;
    },
    write(stream, buffer, offset, length, position, canOwn) {
      assert(offset >= 0);
      assert(buffer.subarray, "FS.write expects a TypedArray");
      if (length < 0 || position < 0) throw new FS.ErrnoError(EINVAL);
      if (FS.isClosed(stream)) throw new FS.ErrnoError(EBADF);
      if ((stream.flags & 2097155) === 0) throw new FS.ErrnoError(EBADF);
      if (FS.isDir(stream.node.mode)) throw new FS.ErrnoError(31);
      if (!stream.stream_ops.write) throw new FS.ErrnoError(EINVAL);
      if (stream.seekable && stream.flags & O_APPEND) FS.llseek(stream, 0, 2);
      var seeking = typeof position !== "undefined";
      if (!seeking) position = stream.position;
      else if (!stream.seekable) throw new FS.ErrnoError(70);
      var bytesWritten = stream.stream_ops.write(
        stream,
        buffer,
        offset,
        length,
        position,
        canOwn,
      );
      if (!seeking) stream.position += bytesWritten;
      return bytesWritten;
    },
    mmap(stream, length, position, prot, flags) {
      if (prot & PROT_WRITE && !(flags & 2) && (stream.flags & 2097155) !== 2) {
        throw new FS.ErrnoError(2);
      }
      if ((stream.flags & 2097155) === 1) throw new FS.ErrnoError(2);
      if (!stream.stream_ops.mmap) throw new FS.ErrnoError(43);
      if (!length) throw new FS.ErrnoError(EINVAL);
      return stream.stream_ops.mmap(stream, length, position, prot, flags);
    },
    msync(stream, buffer, offset, length, mmapFlags) {
      assert(offset >= 0);
      if (!stream.stream_ops.msync) return 0;
      return stream.stream_ops.msync(stream, buffer, offset, length, mmapFlags);
    },
    ioctl(stream, cmd, arg) {
      if (!stream.stream_ops.ioctl) throw new FS.ErrnoError(ENOTTY);
      return stream.stream_ops.ioctl(stream, cmd, arg);
    },
    readFile(path, opts = {}) {
      opts.flags ??= 0;
      opts.encoding ??= "binary";
      if (opts.encoding !== "utf8" && opts.encoding !== "binary") {
        abort(`Invalid encoding type "${opts.encoding}"`);
      }
      var stream = FS.open(path, opts.flags);
      var stat = FS.stat(path);
      var length = stat.size;
      var buf = new Uint8Array(length);
      FS.read(stream, buf, 0, length, 0);
      if (opts.encoding === "utf8") buf = UTF8ArrayToString(buf);
      FS.close(stream);
      return buf;
    },
    writeFile(path, data, opts = {}) {
      opts.flags ??= 513 | O_CREAT;
      var stream = FS.open(path, opts.flags, opts.mode);
      data = FS_fileDataToTypedArray(data);
      FS.write(stream, data, 0, data.byteLength, void 0, opts.canOwn);
      FS.close(stream);
    },
    cwd: () => FS.currentPath,
    chdir(path) {
      var lookup = FS.lookupPath(path, { follow: true });
      if (lookup.node === null) throw new FS.ErrnoError(44);
      if (!FS.isDir(lookup.node.mode)) throw new FS.ErrnoError(54);
      var errCode = FS.nodePermissions(lookup.node, "x");
      if (errCode) throw new FS.ErrnoError(errCode);
      FS.currentPath = lookup.path;
    },
    createDefaultDirectories() {
      FS.mkdir("/tmp");
      FS.mkdir("/home");
      FS.mkdir("/home/web_user");
    },
    createDefaultDevices() {
      FS.mkdir("/dev");
      FS.registerDevice(FS.makedev(1, 3), {
        read: () => 0,
        write: (stream, buffer, offset, length) => length,
        llseek: () => 0,
      });
      FS.mkdev("/dev/null", FS.makedev(1, 3));
      TTY.register(FS.makedev(5, 0), TTY.default_tty_ops);
      TTY.register(FS.makedev(6, 0), TTY.default_tty1_ops);
      FS.mkdev("/dev/tty", FS.makedev(5, 0));
      FS.mkdev("/dev/tty1", FS.makedev(6, 0));
      var randomBuffer = new Uint8Array(1024),
        randomLeft = 0;
      var randomByte = () => {
        if (!randomLeft) {
          randomFill(randomBuffer);
          randomLeft = randomBuffer.byteLength;
        }
        return randomBuffer[--randomLeft];
      };
      FS.createDevice("/dev", "random", randomByte);
      FS.createDevice("/dev", "urandom", randomByte);
      FS.mkdir("/dev/shm");
      FS.mkdir("/dev/shm/tmp");
    },
    createSpecialDirectories() {
      FS.mkdir("/proc");
      var proc_self = FS.mkdir("/proc/self");
      FS.mkdir("/proc/self/fd");
      FS.mount(
        {
          mount() {
            var node = FS.createNode(proc_self, "fd", 16895, 73);
            node.stream_ops = { llseek: MEMFS.stream_ops.llseek };
            node.node_ops = {
              lookup(parent, name) {
                var fd = +name;
                var stream = FS.getStreamChecked(fd);
                var ret = {
                  parent: null,
                  mount: { mountpoint: "fake" },
                  node_ops: { readlink: () => stream.path },
                  id: fd + 1,
                };
                ret.parent = ret;
                return ret;
              },
              readdir() {
                return Array.from(FS.streams.entries())
                  .filter(([k, v]) => v)
                  .map(([k, v]) => k.toString());
              },
            };
            return node;
          },
        },
        {},
        "/proc/self/fd",
      );
    },
    createStandardStreams(input, output, error) {
      if (input) FS.createDevice("/dev", "stdin", input);
      else FS.symlink("/dev/tty", "/dev/stdin");
      if (output) FS.createDevice("/dev", "stdout", null, output);
      else FS.symlink("/dev/tty", "/dev/stdout");
      if (error) FS.createDevice("/dev", "stderr", null, error);
      else FS.symlink("/dev/tty1", "/dev/stderr");
      var stdin = FS.open("/dev/stdin", 0);
      var stdout = FS.open("/dev/stdout", 1);
      var stderr = FS.open("/dev/stderr", 1);
      assert(stdin.fd === 0, `invalid handle for stdin (${stdin.fd})`);
      assert(stdout.fd === 1, `invalid handle for stdout (${stdout.fd})`);
      assert(stderr.fd === 2, `invalid handle for stderr (${stderr.fd})`);
    },
    staticInit() {
      assert(
        !ENVIRONMENT_IS_PTHREAD,
        "FS is only available on the main thread",
      );
      FS.nameTable.length = 4096;
      FS.mount(MEMFS, {}, "/");
      FS.createDefaultDirectories();
      FS.createDefaultDevices();
      FS.createSpecialDirectories();
    },
    init(input, output, error) {
      assert(
        !ENVIRONMENT_IS_PTHREAD,
        "FS is only available on the main thread",
      );
      assert(
        !FS.initialized,
        "FS.init was previously called. If you want to initialize later with custom parameters, remove any earlier calls (note that one is automatically added to the generated code)",
      );
      FS.initialized = true;
      input ??= Module["stdin"];
      output ??= Module["stdout"];
      error ??= Module["stderr"];
      FS.createStandardStreams(input, output, error);
    },
    quit() {
      FS.initialized = false;
      _fflush(0);
      for (var stream of FS.streams) if (stream) FS.close(stream);
    },
    analyzePath(path, dontResolveLastLink = false) {
      warnOnce(
        "FS.analyzePath is deprecated; use FS.lookupPath or FS.stat instead",
      );
      try {
        var lookup = FS.lookupPath(path, { follow: !dontResolveLastLink });
        path = lookup.path;
      } catch (e) {}
      var ret = {
        isRoot: false,
        exists: false,
        error: 0,
        name: null,
        path: null,
        object: null,
        parentExists: false,
        parentPath: null,
        parentObject: null,
      };
      try {
        lookup = FS.lookupPath(path, { parent: true });
        ret.parentExists = true;
        ret.parentPath = lookup.path;
        ret.parentObject = lookup.node;
        ret.name = PATH.basename(path);
        lookup = FS.lookupPath(path, { follow: !dontResolveLastLink });
        ret.exists = true;
        ret.path = lookup.path;
        ret.object = lookup.node;
        ret.name = lookup.node.name;
        ret.isRoot = lookup.path === "/";
      } catch (e) {
        ret.error = e.errno;
      }
      return ret;
    },
    createPath(parent, path, canRead, canWrite) {
      parent = typeof parent === "string" ? parent : FS.getPath(parent);
      var parts = path.split("/").reverse();
      while (parts.length) {
        var part = parts.pop();
        if (!part) continue;
        var current = PATH.join2(parent, part);
        try {
          FS.mkdir(current);
        } catch (e) {
          if (e.errno != 20) throw e;
        }
        parent = current;
      }
      return current;
    },
    createFile(parent, name, properties, canRead, canWrite) {
      var path = PATH.join2(
        typeof parent === "string" ? parent : FS.getPath(parent),
        name,
      );
      var mode = FS_getMode(canRead, canWrite);
      return FS.create(path, mode);
    },
    createDataFile(parent, name, data, canRead, canWrite, canOwn) {
      var path = name;
      if (parent) {
        parent = typeof parent === "string" ? parent : FS.getPath(parent);
        path = name ? PATH.join2(parent, name) : parent;
      }
      var mode = FS_getMode(canRead, canWrite);
      var node = FS.create(path, mode);
      if (data) {
        data = FS_fileDataToTypedArray(data);
        FS.chmod(node, mode | 146);
        var stream = FS.open(node, 513 | O_CREAT);
        FS.write(stream, data, 0, data.length, 0, canOwn);
        FS.close(stream);
        FS.chmod(node, mode);
      }
    },
    createDevice(parent, name, input, output) {
      var path = PATH.join2(
        typeof parent === "string" ? parent : FS.getPath(parent),
        name,
      );
      var mode = FS_getMode(!!input, !!output);
      FS.createDevice.major ??= 64;
      var dev = FS.makedev(FS.createDevice.major++, 0);
      FS.registerDevice(dev, {
        open(stream) {
          stream.seekable = false;
        },
        close(stream) {
          if (output?.buffer?.length) output(10);
        },
        read(stream, buffer, offset, length, pos) {
          var bytesRead = 0;
          for (var i = 0; i < length; i++) {
            var result;
            try {
              result = input();
            } catch (e) {
              throw new FS.ErrnoError(29);
            }
            if (result === void 0 && !bytesRead) throw new FS.ErrnoError(6);
            if (result === null || result === void 0) break;
            bytesRead++;
            buffer[offset + i] = result;
          }
          if (bytesRead) stream.node.atime = Date.now();
          return bytesRead;
        },
        write(stream, buffer, offset, length, pos) {
          for (var i = 0; i < length; i++) {
            try {
              output(buffer[offset + i]);
            } catch (e) {
              throw new FS.ErrnoError(29);
            }
          }
          if (length) stream.node.mtime = stream.node.ctime = Date.now();
          return i;
        },
      });
      return FS.mkdev(path, mode, dev);
    },
    forceLoadFile(obj) {
      if (obj.isDevice || obj.isFolder || obj.link || obj.contents) return true;
      if (globalThis.XMLHttpRequest) {
        abort(
          "Lazy loading should have been performed (contents set) in createLazyFile, but it was not. Lazy loading only works in web workers. Use --embed-file or --preload-file in emcc on the main thread.",
        );
      } else {
        try {
          obj.contents = readBinary(obj.url);
        } catch (e) {
          throw new FS.ErrnoError(29);
        }
      }
    },
    createLazyFile(parent, name, url, canRead, canWrite) {
      class LazyUint8Array {
        lengthKnown = false;
        chunks = [];
        get(idx) {
          if (idx > this.length - 1 || idx < 0) return;
          var chunkOffset = idx % this.chunkSize;
          var chunkNum = (idx / this.chunkSize) | 0;
          return this.getter(chunkNum)[chunkOffset];
        }
        setDataGetter(getter) {
          this.getter = getter;
        }
        cacheLength() {
          var xhr = new XMLHttpRequest();
          xhr.open("HEAD", url, false);
          xhr.send(null);
          if (!((xhr.status >= 200 && xhr.status < 300) || xhr.status === 304)) {
            abort(`Couldn't load ${url}. Status: ${xhr.status}`);
          }
          var datalength = Number(xhr.getResponseHeader("Content-length"));
          var header;
          var hasByteServing = (header = xhr.getResponseHeader("Accept-Ranges"))
            && header === "bytes";
          var usesGzip = (header = xhr.getResponseHeader("Content-Encoding"))
            && header === "gzip";
          var chunkSize = 1048576;
          if (!hasByteServing) chunkSize = datalength;
          var doXHR = (from, to) => {
            if (from > to) {
              abort(`invalid range (${from}, ${to}) or no bytes requested!`);
            }
            if (to > datalength - 1) {
              abort(`only ${datalength} bytes available! programmer error!`);
            }
            var xhr = new XMLHttpRequest();
            xhr.open("GET", url, false);
            if (datalength !== chunkSize) {
              xhr.setRequestHeader("Range", `bytes=${from}-${to}`);
            }
            xhr.responseType = "arraybuffer";
            if (xhr.overrideMimeType) {
              xhr.overrideMimeType("text/plain; charset=x-user-defined");
            }
            xhr.send(null);
            if (
              !((xhr.status >= 200 && xhr.status < 300) || xhr.status === 304)
            ) {
              abort(`Couldn't load ${url}. Status: ${xhr.status}`);
            }
            if (xhr.response !== void 0) {
              return new Uint8Array(xhr.response || []);
            }
            return intArrayFromString(xhr.responseText ?? "", true);
          };
          var lazyArray = this;
          lazyArray.setDataGetter((chunkNum) => {
            var start = chunkNum * chunkSize;
            var end = (chunkNum + 1) * chunkSize - 1;
            end = Math.min(end, datalength - 1);
            if (typeof lazyArray.chunks[chunkNum] === "undefined") {
              lazyArray.chunks[chunkNum] = doXHR(start, end);
            }
            if (typeof lazyArray.chunks[chunkNum] === "undefined") {
              abort("doXHR failed!");
            }
            return lazyArray.chunks[chunkNum];
          });
          if (usesGzip || !datalength) {
            chunkSize = datalength = 1;
            datalength = this.getter(0).length;
            chunkSize = datalength;
            out(
              "LazyFiles on gzip forces download of the whole file when length is accessed",
            );
          }
          this._length = datalength;
          this._chunkSize = chunkSize;
          this.lengthKnown = true;
        }
        get length() {
          if (!this.lengthKnown) this.cacheLength();
          return this._length;
        }
        get chunkSize() {
          if (!this.lengthKnown) this.cacheLength();
          return this._chunkSize;
        }
      }
      if (globalThis.XMLHttpRequest) {
        if (!ENVIRONMENT_IS_WORKER) {
          abort(
            "Cannot do synchronous binary XHRs outside webworkers in modern browsers. Use --embed-file or --preload-file in emcc",
          );
        }
        var lazyArray = new LazyUint8Array();
        var properties = { isDevice: false, contents: lazyArray };
      } else properties = { isDevice: false, url };
      var node = FS.createFile(parent, name, properties, canRead, canWrite);
      if (properties.contents) node.contents = properties.contents;
      else if (properties.url) {
        node.contents = null;
        node.url = properties.url;
      }
      Object.defineProperties(node, {
        usedBytes: {
          get: function() {
            return this.contents.length;
          },
        },
      });
      var stream_ops = {};
      for (const [key, fn] of Object.entries(node.stream_ops)) {
        stream_ops[key] = (...args) => {
          FS.forceLoadFile(node);
          return fn(...args);
        };
      }
      function writeChunks(stream, buffer, offset, length, position) {
        var contents = stream.node.contents;
        if (position >= contents.length) return 0;
        var size = Math.min(contents.length - position, length);
        assert(size >= 0);
        if (contents.slice) {
          for (var i = 0; i < size; i++) {
            buffer[offset + i] = contents[position + i];
          }
        } else {
          for (i = 0; i < size; i++) {
            buffer[offset + i] = contents.get(position + i);
          }
        }
        return size;
      }
      stream_ops.read = (stream, buffer, offset, length, position) => {
        FS.forceLoadFile(node);
        return writeChunks(stream, buffer, offset, length, position);
      };
      stream_ops.mmap = (stream, length, position) => {
        FS.forceLoadFile(node);
        var ptr = mmapAlloc(length);
        if (!ptr) throw new FS.ErrnoError(48);
        writeChunks(stream, (growMemViews(), HEAP8), ptr, length, position);
        return { ptr, allocated: true };
      };
      node.stream_ops = stream_ops;
      return node;
    },
  };
  var SYSCALLS = {
    currentUmask: 18,
    calculateAt(dirfd, path, allowEmpty = false) {
      if (PATH.isAbs(path)) return path;
      var dir;
      if (dirfd === -100) dir = FS.cwd();
      else {
        var dirstream = SYSCALLS.getStreamFromFD(dirfd);
        dir = dirstream.path;
      }
      if (path.length == 0) {
        if (!allowEmpty) throw new FS.ErrnoError(44);
        return dir;
      }
      return dir + "/" + path;
    },
    writeStat(buf, stat) {
      (growMemViews(), HEAPU32)[buf >> 2] = stat.dev;
      (growMemViews(), HEAPU32)[(buf + 4) >> 2] = stat.mode;
      (growMemViews(), HEAPU32)[(buf + 8) >> 2] = stat.nlink;
      (growMemViews(), HEAPU32)[(buf + 12) >> 2] = stat.uid;
      (growMemViews(), HEAPU32)[(buf + 16) >> 2] = stat.gid;
      (growMemViews(), HEAPU32)[(buf + 20) >> 2] = stat.rdev;
      (growMemViews(), HEAP64)[(buf + 24) >> 3] = BigInt(stat.size);
      (growMemViews(), HEAP32)[(buf + 32) >> 2] = 4096;
      (growMemViews(), HEAP32)[(buf + 36) >> 2] = stat.blocks;
      var atime = stat.atime.getTime();
      var mtime = stat.mtime.getTime();
      var ctime = stat.ctime.getTime();
      (growMemViews(), HEAP64)[(buf + 40) >> 3] = BigInt(
        Math.floor(atime / 1e3),
      );
      (growMemViews(), HEAPU32)[(buf + 48) >> 2] = (atime % 1e3) * 1e3 * 1e3;
      (growMemViews(), HEAP64)[(buf + 56) >> 3] = BigInt(
        Math.floor(mtime / 1e3),
      );
      (growMemViews(), HEAPU32)[(buf + 64) >> 2] = (mtime % 1e3) * 1e3 * 1e3;
      (growMemViews(), HEAP64)[(buf + 72) >> 3] = BigInt(
        Math.floor(ctime / 1e3),
      );
      (growMemViews(), HEAPU32)[(buf + 80) >> 2] = (ctime % 1e3) * 1e3 * 1e3;
      (growMemViews(), HEAP64)[(buf + 88) >> 3] = BigInt(stat.ino);
      return 0;
    },
    writeStatFs(buf, stats) {
      (growMemViews(), HEAPU32)[(buf + 4) >> 2] = stats.bsize;
      (growMemViews(), HEAPU32)[(buf + 60) >> 2] = stats.bsize;
      (growMemViews(), HEAP64)[(buf + 8) >> 3] = BigInt(stats.blocks);
      (growMemViews(), HEAP64)[(buf + 16) >> 3] = BigInt(stats.bfree);
      (growMemViews(), HEAP64)[(buf + 24) >> 3] = BigInt(stats.bavail);
      (growMemViews(), HEAP64)[(buf + 32) >> 3] = BigInt(stats.files);
      (growMemViews(), HEAP64)[(buf + 40) >> 3] = BigInt(stats.ffree);
      (growMemViews(), HEAPU32)[(buf + 48) >> 2] = stats.fsid;
      (growMemViews(), HEAPU32)[(buf + 64) >> 2] = stats.flags;
      (growMemViews(), HEAPU32)[(buf + 56) >> 2] = stats.namelen;
    },
    doMsync(addr, stream, len, flags, offset) {
      if (!FS.isFile(stream.node.mode)) throw new FS.ErrnoError(43);
      if (flags & 2) return 0;
      var buffer = (growMemViews(), HEAPU8).subarray(addr, addr + len);
      FS.msync(stream, buffer, offset, len, flags);
    },
    getStreamFromFD(fd) {
      var stream = FS.getStreamChecked(fd);
      return stream;
    },
    varargs: void 0,
    getStr(ptr) {
      var ret = UTF8ToString(ptr);
      return ret;
    },
  };
  function ___syscall_dup(fd) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(2, 0, 1, fd);
    try {
      var old = SYSCALLS.getStreamFromFD(fd);
      return FS.dupStream(old).fd;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  const O_CLOEXEC = 524288;
  function ___syscall_dup3(fd, newfd, flags) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(3, 0, 1, fd, newfd, flags);
    }
    try {
      if (fd === newfd) return -EINVAL;
      if (flags & ~O_CLOEXEC) return -EINVAL;
      var old = SYSCALLS.getStreamFromFD(fd);
      if (newfd < 0 || newfd >= FS_MAX_OPEN_FDS) return -EBADF;
      var existing = FS.getStream(newfd);
      if (existing) FS.close(existing);
      var stream = FS.dupStream(old, newfd);
      if (flags & O_CLOEXEC) stream.flags |= O_CLOEXEC;
      return stream.fd;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  const F_DUPFD = 0;
  const F_GETFD = 1;
  const F_GETFL = 3;
  const F_GETLK = 12;
  const F_SETFD = 2;
  const F_SETFL = 4;
  const F_SETLK = 13;
  const F_SETLKW = 14;
  const F_UNLCK = 2;
  var HEAP16;
  const O_ASYNC = 8192;
  const O_DIRECT = 16384;
  const O_NOATIME = 262144;
  const O_NONBLOCK = 2048;
  var syscallGetVarargI = () => {
    assert(SYSCALLS.varargs != void 0);
    var ret = (growMemViews(), HEAP32)[+SYSCALLS.varargs >> 2];
    SYSCALLS.varargs += 4;
    return ret;
  };
  function ___syscall_fcntl64(fd, cmd, varargs) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(4, 0, 1, fd, cmd, varargs);
    }
    SYSCALLS.varargs = varargs;
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      switch (cmd) {
        case F_DUPFD:
          var arg = syscallGetVarargI();
          if (arg < 0) return -EINVAL;
          while (FS.streams[arg]) arg++;
          var newStream;
          newStream = FS.dupStream(stream, arg);
          return newStream.fd;
        case F_GETFD:
        case F_SETFD:
          return 0;
        case F_GETFL:
          return stream.flags;
        case F_SETFL:
          arg = syscallGetVarargI();
          var mask = O_APPEND | O_ASYNC | O_DIRECT | O_NOATIME | O_NONBLOCK;
          stream.flags = (stream.flags & ~mask) | (arg & mask);
          return 0;
        case F_GETLK:
          arg = syscallGetVarargP();
          (growMemViews(), HEAP16)[(arg + 0) >> 1] = F_UNLCK;
          return 0;
        case F_SETLK:
        case F_SETLKW:
          return 0;
      }
      return -EINVAL;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function ___syscall_fstat64(fd, buf) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(5, 0, 1, fd, buf);
    try {
      return SYSCALLS.writeStat(buf, FS.fstat(fd));
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  const FIONBIO = 21537;
  const FIONREAD = 21531;
  const NCCS = 32;
  const TCFLSH = 21515;
  const TCGETA = 21509;
  const TCGETS = 21505;
  const TCSETA = 21510;
  const TCSETAF = 21512;
  const TCSETAW = 21511;
  const TCSETS = 21506;
  const TCSETSF = 21508;
  const TCSETSW = 21507;
  const TIOCGPGRP = 21519;
  const TIOCGWINSZ = 21523;
  const TIOCSPGRP = 21520;
  const TIOCSWINSZ = 21524;
  function ___syscall_ioctl(fd, op, varargs) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(6, 0, 1, fd, op, varargs);
    }
    SYSCALLS.varargs = varargs;
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      switch (op) {
        case TCGETA:
          if (!stream.tty) return -ENOTTY;
          return 0;
        case TCGETS:
          if (!stream.tty) return -ENOTTY;
          if (stream.tty.ops.ioctl_tcgets) {
            var termios = stream.tty.ops.ioctl_tcgets(stream);
            var argp = syscallGetVarargP();
            (growMemViews(), HEAP32)[argp >> 2] = termios.c_iflag || 0;
            (growMemViews(), HEAP32)[(argp + 4) >> 2] = termios.c_oflag || 0;
            (growMemViews(), HEAP32)[(argp + 8) >> 2] = termios.c_cflag || 0;
            (growMemViews(), HEAP32)[(argp + 12) >> 2] = termios.c_lflag || 0;
            for (var i = 0; i < NCCS; i++) {
              (growMemViews(), HEAP8)[argp + i + 17] = termios.c_cc[i] || 0;
            }
            return 0;
          }
          return 0;
        case TCSETA:
        case TCSETAW:
        case TCSETAF:
          if (!stream.tty) return -ENOTTY;
          return 0;
        case TCSETS:
        case TCSETSW:
        case TCSETSF:
          if (!stream.tty) return -ENOTTY;
          if (stream.tty.ops.ioctl_tcsets) {
            argp = syscallGetVarargP();
            var c_iflag = (growMemViews(), HEAP32)[argp >> 2];
            var c_oflag = (growMemViews(), HEAP32)[(argp + 4) >> 2];
            var c_cflag = (growMemViews(), HEAP32)[(argp + 8) >> 2];
            var c_lflag = (growMemViews(), HEAP32)[(argp + 12) >> 2];
            var c_cc = [];
            for (i = 0; i < NCCS; i++) {
              c_cc.push((growMemViews(), HEAP8)[argp + i + 17]);
            }
            return stream.tty.ops.ioctl_tcsets(stream.tty, op, {
              c_iflag,
              c_oflag,
              c_cflag,
              c_lflag,
              c_cc,
            });
          }
          return 0;
        case TIOCGPGRP:
          if (!stream.tty) return -ENOTTY;
          argp = syscallGetVarargP();
          (growMemViews(), HEAP32)[argp >> 2] = 0;
          return 0;
        case TIOCSPGRP:
          if (!stream.tty) return -ENOTTY;
          return -EINVAL;
        case FIONBIO:
        case FIONREAD:
          argp = syscallGetVarargP();
          return FS.ioctl(stream, op, argp);
        case TIOCGWINSZ:
          if (!stream.tty) return -ENOTTY;
          if (stream.tty.ops.ioctl_tiocgwinsz) {
            var winsize = stream.tty.ops.ioctl_tiocgwinsz(stream.tty);
            argp = syscallGetVarargP();
            (growMemViews(), HEAP16)[argp >> 1] = winsize[0];
            (growMemViews(), HEAP16)[(argp + 2) >> 1] = winsize[1];
          }
          return 0;
        case TIOCSWINSZ:
          if (!stream.tty) return -ENOTTY;
          return 0;
        case TCFLSH:
          if (!stream.tty) return -ENOTTY;
          return 0;
        default:
          return -EINVAL;
      }
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function ___syscall_lstat64(path, buf) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(7, 0, 1, path, buf);
    try {
      path = SYSCALLS.getStr(path);
      return SYSCALLS.writeStat(buf, FS.lstat(path));
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  const AT_EMPTY_PATH = 4096;
  const AT_NO_AUTOMOUNT = 2048;
  const AT_SYMLINK_NOFOLLOW = 256;
  function ___syscall_newfstatat(dirfd, path, buf, flags) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(8, 0, 1, dirfd, path, buf, flags);
    }
    try {
      path = SYSCALLS.getStr(path);
      var nofollow = flags & AT_SYMLINK_NOFOLLOW;
      var allowEmpty = flags & AT_EMPTY_PATH;
      flags &= ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH | AT_NO_AUTOMOUNT);
      assert(!flags, `unknown flags in __syscall_newfstatat: ${flags}`);
      path = SYSCALLS.calculateAt(dirfd, path, allowEmpty);
      return SYSCALLS.writeStat(buf, nofollow ? FS.lstat(path) : FS.stat(path));
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function ___syscall_openat(dirfd, path, flags, varargs) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(9, 0, 1, dirfd, path, flags, varargs);
    }
    SYSCALLS.varargs = varargs;
    try {
      path = SYSCALLS.getStr(path);
      path = SYSCALLS.calculateAt(dirfd, path);
      var mode = varargs ? syscallGetVarargI() : 0;
      if (flags & O_CREAT) mode &= ~SYSCALLS.currentUmask;
      return FS.open(path, flags, mode).fd;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function ___syscall_renameat(olddirfd, oldpath, newdirfd, newpath) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(10, 0, 1, olddirfd, oldpath, newdirfd, newpath);
    }
    try {
      oldpath = SYSCALLS.getStr(oldpath);
      newpath = SYSCALLS.getStr(newpath);
      oldpath = SYSCALLS.calculateAt(olddirfd, oldpath);
      newpath = SYSCALLS.calculateAt(newdirfd, newpath);
      FS.rename(oldpath, newpath);
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function ___syscall_stat64(path, buf) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(11, 0, 1, path, buf);
    try {
      path = SYSCALLS.getStr(path);
      return SYSCALLS.writeStat(buf, FS.stat(path));
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  const AT_REMOVEDIR = 512;
  function ___syscall_unlinkat(dirfd, path, flags) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(12, 0, 1, dirfd, path, flags);
    }
    try {
      path = SYSCALLS.getStr(path);
      path = SYSCALLS.calculateAt(dirfd, path);
      if (!flags) FS.unlink(path);
      else if (flags === AT_REMOVEDIR) FS.rmdir(path);
      else return -EINVAL;
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  var __abort_js = () => abort("native code called abort()");
  var AsciiToString_cache = {};
  var AsciiToString = (ptr) => {
    var origPtr = ptr;
    var useCache = ptr >= 1024 && ptr < 1732993;
    if (useCache) {
      var rtn = AsciiToString_cache[origPtr];
      if (rtn != null) return rtn;
    }
    var str = "";
    while (1) {
      var ch = (growMemViews(), HEAPU8)[ptr++];
      if (!ch) break;
      str += String.fromCharCode(ch);
    }
    if (useCache) AsciiToString_cache[origPtr] = str;
    return str;
  };
  var embindRepr = (v) => {
    if (v === null) return "null";
    var t = typeof v;
    if (t === "object" || t === "array" || t === "function") {
      return v.toString();
    } else return "" + v;
  };
  var assertIntegerRange = (typeName, value, minRange, maxRange) => {
    if (value < minRange || value > maxRange) {
      throw new TypeError(
        `Passing a number "${
          embindRepr(value)
        }" from JS side to C/C++ side to an argument of type "${typeName}", which is outside the valid range [${minRange}, ${maxRange}]!`,
      );
    }
  };
  var HEAPU16;
  var HEAPU64;
  var integerReadValueFromPointer = (name, width, signed) => {
    switch (width) {
      case 1:
        return signed
          ? (pointer) => (growMemViews(), HEAP8)[pointer]
          : (pointer) => (growMemViews(), HEAPU8)[pointer];
      case 2:
        return signed
          ? (pointer) => (growMemViews(), HEAP16)[pointer >> 1]
          : (pointer) => (growMemViews(), HEAPU16)[pointer >> 1];
      case 4:
        return signed
          ? (pointer) => (growMemViews(), HEAP32)[pointer >> 2]
          : (pointer) => (growMemViews(), HEAPU32)[pointer >> 2];
      case 8:
        return signed
          ? (pointer) => (growMemViews(), HEAP64)[pointer >> 3]
          : (pointer) => (growMemViews(), HEAPU64)[pointer >> 3];
      default:
        throw new TypeError(`invalid integer width (${width}): ${name}`);
    }
  };
  var awaitingDependencies = {};
  var registeredTypes = {};
  class BindingError extends Error {
    constructor(message) {
      super(message);
      this.name = "BindingError";
    }
  }
  var throwBindingError = (message) => {
    throw new BindingError(message);
  };
  var typeDependencies = {};
  function sharedRegisterType(typeID, registeredInstance, options = {}) {
    var name = registeredInstance.name;
    if (!typeID) {
      throwBindingError(
        `type "${name}" must have a positive integer typeid pointer`,
      );
    }
    if (registeredTypes[typeID]) {
      if (options.ignoreDuplicateRegistrations) return;
      else throwBindingError(`Cannot register type '${name}' twice`);
    }
    registeredTypes[typeID] = registeredInstance;
    delete typeDependencies[typeID];
    if (awaitingDependencies[typeID]) {
      var callbacks = awaitingDependencies[typeID];
      delete awaitingDependencies[typeID];
      callbacks.forEach((cb) => cb());
    }
  }
  function registerType(typeID, registeredInstance, options = {}) {
    return sharedRegisterType(typeID, registeredInstance, options);
  }
  var __embind_register_bigint = (typeID, name, size, minRange, maxRange) => {
    name = AsciiToString(name);
    const isUnsignedType = minRange === 0n;
    let fromWireType = (value) => value;
    if (isUnsignedType) {
      const bitSize = size * 8;
      fromWireType = (value) => BigInt.asUintN(bitSize, value);
      maxRange = fromWireType(maxRange);
    }
    registerType(typeID, {
      name,
      fromWireType,
      toWireType: (destructors, value) => {
        if (typeof value === "number") value = BigInt(value);
        else if (typeof value !== "bigint") {
          throw new TypeError(
            `Cannot convert "${embindRepr(value)}" to ${name}`,
          );
        }
        assertIntegerRange(name, value, minRange, maxRange);
        return value;
      },
      readValueFromPointer: integerReadValueFromPointer(
        name,
        size,
        !isUnsignedType,
      ),
    });
  };
  var __embind_register_bool = (typeID, name, trueValue, falseValue) => {
    name = AsciiToString(name);
    registerType(typeID, {
      name,
      fromWireType: function(wt) {
        return !!wt;
      },
      toWireType: function(destructors, o) {
        return o ? trueValue : falseValue;
      },
      readValueFromPointer: function(pointer) {
        return this.fromWireType((growMemViews(), HEAPU8)[pointer]);
      },
    });
  };
  var downcastPointer = (ptr, ptrClass, desiredClass) => {
    if (ptrClass === desiredClass) return ptr;
    if (void 0 === desiredClass.baseClass) return null;
    var rv = downcastPointer(ptr, ptrClass, desiredClass.baseClass);
    if (rv === null) return null;
    return desiredClass.downcast(rv);
  };
  var getBasestPointer = (class_, ptr) => {
    if (ptr === void 0) throwBindingError("ptr should not be undefined");
    while (class_.baseClass) {
      ptr = class_.upcast(ptr);
      class_ = class_.baseClass;
    }
    return ptr;
  };
  var registeredInstances = new Map();
  var getInheritedInstance = (class_, ptr) => {
    ptr = getBasestPointer(class_, ptr);
    return registeredInstances.get(ptr);
  };
  class InternalError extends Error {
    constructor(message) {
      super(message);
      this.name = "InternalError";
    }
  }
  var throwInternalError = (message) => {
    throw new InternalError(message);
  };
  var makeClassHandle = (prototype, record) => {
    if (!record.ptrType || !record.ptr) {
      throwInternalError("makeClassHandle requires ptr and ptrType");
    }
    var hasSmartPtrType = !!record.smartPtrType;
    var hasSmartPtr = !!record.smartPtr;
    if (hasSmartPtrType !== hasSmartPtr) {
      throwInternalError("Both smartPtrType and smartPtr must be specified");
    }
    record.count = { value: 1 };
    return attachFinalizer(
      Object.create(prototype, { $$: { value: record, writable: true } }),
    );
  };
  var registeredPointers = {};
  function RegisteredPointer_fromWireType(ptr) {
    var rawPointer = this.getPointee(ptr);
    if (!rawPointer) {
      this.destructor(ptr);
      return null;
    }
    var registeredInstance = getInheritedInstance(
      this.registeredClass,
      rawPointer,
    );
    if (void 0 !== registeredInstance) {
      if (0 === registeredInstance.$$.count.value) {
        registeredInstance.$$.ptr = rawPointer;
        registeredInstance.$$.smartPtr = ptr;
        return registeredInstance["clone"]();
      } else {
        var rv = registeredInstance["clone"]();
        this.destructor(ptr);
        return rv;
      }
    }
    function makeDefaultHandle() {
      if (this.isSmartPointer) {
        return makeClassHandle(this.registeredClass.instancePrototype, {
          ptrType: this.pointeeType,
          ptr: rawPointer,
          smartPtrType: this,
          smartPtr: ptr,
        });
      } else {
        return makeClassHandle(this.registeredClass.instancePrototype, {
          ptrType: this,
          ptr,
        });
      }
    }
    var actualType = this.registeredClass.getActualType(rawPointer);
    var registeredPointerRecord = registeredPointers[actualType];
    if (!registeredPointerRecord) return makeDefaultHandle.call(this);
    var toType;
    if (this.isConst) toType = registeredPointerRecord.constPointerType;
    else toType = registeredPointerRecord.pointerType;
    var dp = downcastPointer(
      rawPointer,
      this.registeredClass,
      toType.registeredClass,
    );
    if (dp === null) return makeDefaultHandle.call(this);
    if (this.isSmartPointer) {
      return makeClassHandle(toType.registeredClass.instancePrototype, {
        ptrType: toType,
        ptr: dp,
        smartPtrType: this,
        smartPtr: ptr,
      });
    } else {
      return makeClassHandle(toType.registeredClass.instancePrototype, {
        ptrType: toType,
        ptr: dp,
      });
    }
  }
  var finalizationRegistry = false;
  var detachFinalizer = () => {};
  var runDestructor = ($$) => {
    if ($$.smartPtr) $$.smartPtrType.rawDestructor($$.smartPtr);
    else $$.ptrType.registeredClass.rawDestructor($$.ptr);
  };
  var releaseClassHandle = ($$) => {
    $$.count.value -= 1;
    var toDelete = 0 === $$.count.value;
    if (toDelete) runDestructor($$);
  };
  var attachFinalizer = (handle) => {
    if (!globalThis.FinalizationRegistry) {
      attachFinalizer = (handle) => handle;
      return handle;
    }
    finalizationRegistry = new FinalizationRegistry((info) => {
      console.warn(info.leakWarning);
      releaseClassHandle(info.$$);
    });
    attachFinalizer = (handle) => {
      var $$ = handle.$$;
      var hasSmartPtr = !!$$.smartPtr;
      if (hasSmartPtr) {
        var info = { $$ };
        var cls = $$.ptrType.registeredClass;
        var err = new Error(
          `Embind found a leaked C++ instance ${cls.name} <${
            ptrToString($$.ptr)
          }>.\nWe'll free it automatically in this case, but this functionality is not reliable across various environments.\nMake sure to invoke .delete() manually once you're done with the instance instead.\nOriginally allocated`,
        );
        if ("captureStackTrace" in Error) {
          Error.captureStackTrace(err, RegisteredPointer_fromWireType);
        }
        info.leakWarning = err.stack.replace(/^Error: /, "");
        finalizationRegistry.register(handle, info, handle);
      }
      return handle;
    };
    detachFinalizer = (handle) => finalizationRegistry.unregister(handle);
    return attachFinalizer(handle);
  };
  var deletionQueue = [];
  var flushPendingDeletes = () => {
    while (deletionQueue.length) {
      var obj = deletionQueue.pop();
      obj.$$.deleteScheduled = false;
      obj["delete"]();
    }
  };
  var shallowCopyInternalPointer = (o) => ({
    count: o.count,
    deleteScheduled: o.deleteScheduled,
    preservePointerOnDelete: o.preservePointerOnDelete,
    ptr: o.ptr,
    ptrType: o.ptrType,
    smartPtr: o.smartPtr,
    smartPtrType: o.smartPtrType,
  });
  var throwInstanceAlreadyDeleted = (obj) => {
    throwBindingError(
      (function(handle) {
        return handle.$$.ptrType.registeredClass.name;
      })(obj) + " instance already deleted",
    );
  };
  function ClassHandle() {}
  function RegisteredClass(
    name,
    constructor,
    instancePrototype,
    rawDestructor,
    baseClass,
    getActualType,
    upcast,
    downcast,
  ) {
    this.name = name;
    this.constructor = constructor;
    this.instancePrototype = instancePrototype;
    this.rawDestructor = rawDestructor;
    this.baseClass = baseClass;
    this.getActualType = getActualType;
    this.upcast = upcast;
    this.downcast = downcast;
    this.pureVirtualFunctions = [];
  }
  var upcastPointer = (ptr, ptrClass, desiredClass) => {
    while (ptrClass !== desiredClass) {
      if (!ptrClass.upcast) {
        throwBindingError(
          `Expected null or instance of ${desiredClass.name}, got an instance of ${ptrClass.name}`,
        );
      }
      ptr = ptrClass.upcast(ptr);
      ptrClass = ptrClass.baseClass;
    }
    return ptr;
  };
  function constNoSmartPtrRawPointerToWireType(destructors, handle) {
    if (handle === null) {
      if (this.isReference) {
        throwBindingError(`null is not a valid ${this.name}`);
      }
      return 0;
    }
    if (!handle.$$) {
      throwBindingError(
        `Cannot pass "${embindRepr(handle)}" as a ${this.name}`,
      );
    }
    if (!handle.$$.ptr) {
      throwBindingError(
        `Cannot pass deleted object as a pointer of type ${this.name}`,
      );
    }
    var handleClass = handle.$$.ptrType.registeredClass;
    var ptr = upcastPointer(handle.$$.ptr, handleClass, this.registeredClass);
    return ptr;
  }
  var emval_freelist = [];
  var emval_handles = [0, 1, , 1, null, 1, true, 1, false, 1];
  var Emval = {
    toValue: (handle) => {
      if (!handle) {
        throwBindingError(`Cannot use deleted val. handle = ${handle}`);
      }
      assert(
        handle === 2 || (emval_handles[handle] !== void 0 && handle % 2 === 0),
        `invalid handle: ${handle}`,
      );
      return emval_handles[handle];
    },
    toHandle: (value) => {
      switch (value) {
        case void 0:
          return 2;
        case null:
          return 4;
        case true:
          return 6;
        case false:
          return 8;
        default: {
          const handle = emval_freelist.pop() || emval_handles.length;
          emval_handles[handle] = value;
          emval_handles[handle + 1] = 1;
          return handle;
        }
      }
    },
  };
  function genericPointerToWireType(destructors, handle) {
    var ptr;
    if (handle === null) {
      if (this.isReference) {
        throwBindingError(`null is not a valid ${this.name}`);
      }
      if (this.isSmartPointer) {
        ptr = this.rawConstructor();
        if (destructors !== null) destructors.push(this.rawDestructor, ptr);
        return ptr;
      } else return 0;
    }
    if (!handle || !handle.$$) {
      throwBindingError(
        `Cannot pass "${embindRepr(handle)}" as a ${this.name}`,
      );
    }
    if (!handle.$$.ptr) {
      throwBindingError(
        `Cannot pass deleted object as a pointer of type ${this.name}`,
      );
    }
    if (!this.isConst && handle.$$.ptrType.isConst) {
      throwBindingError(
        `Cannot convert argument of type ${
          handle.$$.smartPtrType ? handle.$$.smartPtrType.name : handle.$$.ptrType.name
        } to parameter type ${this.name}`,
      );
    }
    var handleClass = handle.$$.ptrType.registeredClass;
    ptr = upcastPointer(handle.$$.ptr, handleClass, this.registeredClass);
    if (this.isSmartPointer) {
      if (void 0 === handle.$$.smartPtr) {
        throwBindingError("Passing raw pointer to smart pointer is illegal");
      }
      switch (this.sharingPolicy) {
        case 0:
          if (handle.$$.smartPtrType === this) ptr = handle.$$.smartPtr;
          else {
            throwBindingError(
              `Cannot convert argument of type ${
                handle.$$.smartPtrType ? handle.$$.smartPtrType.name : handle.$$.ptrType.name
              } to parameter type ${this.name}`,
            );
          }
          break;
        case 1:
          ptr = handle.$$.smartPtr;
          break;
        case 2:
          if (handle.$$.smartPtrType === this) ptr = handle.$$.smartPtr;
          else {
            var clonedHandle = handle["clone"]();
            ptr = this.rawShare(
              ptr,
              Emval.toHandle(() => clonedHandle["delete"]()),
            );
            if (destructors !== null) destructors.push(this.rawDestructor, ptr);
          }
          break;
        default:
          throwBindingError("Unsupported sharing policy");
      }
    }
    return ptr;
  }
  function readPointer(pointer) {
    return this.fromWireType((growMemViews(), HEAPU32)[pointer >> 2]);
  }
  function nonConstNoSmartPtrRawPointerToWireType(destructors, handle) {
    if (handle === null) {
      if (this.isReference) {
        throwBindingError(`null is not a valid ${this.name}`);
      }
      return 0;
    }
    if (!handle.$$) {
      throwBindingError(
        `Cannot pass "${embindRepr(handle)}" as a ${this.name}`,
      );
    }
    if (!handle.$$.ptr) {
      throwBindingError(
        `Cannot pass deleted object as a pointer of type ${this.name}`,
      );
    }
    if (handle.$$.ptrType.isConst) {
      throwBindingError(
        `Cannot convert argument of type ${handle.$$.ptrType.name} to parameter type ${this.name}`,
      );
    }
    var handleClass = handle.$$.ptrType.registeredClass;
    var ptr = upcastPointer(handle.$$.ptr, handleClass, this.registeredClass);
    return ptr;
  }
  function RegisteredPointer(
    name,
    registeredClass,
    isReference,
    isConst,
    isSmartPointer,
    pointeeType,
    sharingPolicy,
    rawGetPointee,
    rawConstructor,
    rawShare,
    rawDestructor,
  ) {
    this.name = name;
    this.registeredClass = registeredClass;
    this.isReference = isReference;
    this.isConst = isConst;
    this.isSmartPointer = isSmartPointer;
    this.pointeeType = pointeeType;
    this.sharingPolicy = sharingPolicy;
    this.rawGetPointee = rawGetPointee;
    this.rawConstructor = rawConstructor;
    this.rawShare = rawShare;
    this.rawDestructor = rawDestructor;
    if (!isSmartPointer && registeredClass.baseClass === void 0) {
      if (isConst) this.toWireType = constNoSmartPtrRawPointerToWireType;
      else this.toWireType = nonConstNoSmartPtrRawPointerToWireType;
    } else {
      this.toWireType = genericPointerToWireType;
      if (isSmartPointer) this.usesDestructor = true;
    }
  }
  var createNamedFunction = (name, func) => Object.defineProperty(func, "name", { value: name });
  var embind__requireFunction = (signature, rawFunction, isAsync = false) => {
    assert(!isAsync, "async bindings are only supported with JSPI");
    signature = AsciiToString(signature);
    var fp = (function() {
      var rtn = getWasmTableEntry(rawFunction);
      return rtn;
    })();
    if (typeof fp !== "function") {
      throwBindingError(
        `unknown function pointer with signature ${signature}: ${rawFunction}`,
      );
    }
    return fp;
  };
  var ensureOverloadTable = (proto, methodName, humanName) => {
    if (void 0 === proto[methodName].overloadTable) {
      var prevFunc = proto[methodName];
      proto[methodName] = function(...args) {
        if (!proto[methodName].overloadTable[args.length]) {
          throwBindingError(
            `Function '${humanName}' called with an invalid number of arguments (${args.length}) - expects one of (${
              proto[methodName].overloadTable
            })!`,
          );
        }
        return proto[methodName].overloadTable[args.length].apply(this, args);
      };
      proto[methodName].overloadTable = [];
      proto[methodName].overloadTable[prevFunc.argCount] = prevFunc;
    }
  };
  var hasOwn = Object.hasOwn;
  var exposePublicSymbol = (name, value, numArguments) => {
    if (hasOwn(Module, name)) {
      if (
        void 0 === numArguments
        || (void 0 !== Module[name].overloadTable
          && void 0 !== Module[name].overloadTable[numArguments])
      ) {
        throwBindingError(`Cannot register public name '${name}' twice`);
      }
      ensureOverloadTable(Module, name, name);
      if (Module[name].overloadTable[numArguments]) {
        throwBindingError(
          `Cannot register multiple overloads of a function with the same number of arguments (${numArguments})!`,
        );
      }
      Module[name].overloadTable[numArguments] = value;
    } else {
      Module[name] = value;
      Module[name].argCount = numArguments;
    }
  };
  var makeLegalFunctionName = (name) => {
    assert(typeof name === "string");
    name = name.replace(/[^a-zA-Z0-9_]/g, "$");
    var f = name.charCodeAt(0);
    if (f >= 48 && f <= 57) return `_${name}`;
    return name;
  };
  var replacePublicSymbol = (name, value, numArguments) => {
    if (!hasOwn(Module, name)) {
      throwInternalError("Replacing nonexistent public symbol");
    }
    if (void 0 !== Module[name].overloadTable && void 0 !== numArguments) {
      Module[name].overloadTable[numArguments] = value;
    } else {
      Module[name] = value;
      Module[name].argCount = numArguments;
    }
  };
  class UnboundTypeError extends Error {}
  var getTypeName = (typeID) => {
    var ptr = ___getTypeName(typeID);
    var rv = AsciiToString(ptr);
    _free(ptr);
    return rv;
  };
  var throwUnboundTypeError = (message, types) => {
    var unboundTypes = [];
    var seen = {};
    types.forEach(function visit(type) {
      if (seen[type]) return;
      if (registeredTypes[type]) return;
      if (typeDependencies[type]) {
        typeDependencies[type].forEach(visit);
        return;
      }
      unboundTypes.push(type);
      seen[type] = true;
    });
    throw new UnboundTypeError(
      `${message}: ` + unboundTypes.map(getTypeName).join([", "]),
    );
  };
  var whenDependentTypesAreResolved = (
    myTypes,
    dependentTypes,
    getTypeConverters,
  ) => {
    myTypes.forEach((type) => (typeDependencies[type] = dependentTypes));
    function onComplete(typeConverters) {
      var myTypeConverters = getTypeConverters(typeConverters);
      if (myTypeConverters.length !== myTypes.length) {
        throwInternalError("Mismatched type converter count");
      }
      for (var i = 0; i < myTypes.length; ++i) {
        registerType(myTypes[i], myTypeConverters[i]);
      }
    }
    var typeConverters = new Array(dependentTypes.length);
    var unregisteredTypes = [];
    var registered = 0;
    for (let [i, dt] of dependentTypes.entries()) {
      if (registeredTypes[dt]) typeConverters[i] = registeredTypes[dt];
      else {
        unregisteredTypes.push(dt);
        (awaitingDependencies[dt] ??= []).push(() => {
          typeConverters[i] = registeredTypes[dt];
          ++registered;
          if (registered === unregisteredTypes.length) {
            onComplete(typeConverters);
          }
        });
      }
    }
    if (0 === unregisteredTypes.length) onComplete(typeConverters);
  };
  var __embind_register_class = (
    typeID,
    pointerTypeID,
    constPointerTypeID,
    baseClassTypeID,
    getActualTypeSignature,
    getActualType,
    upcastSignature,
    upcast,
    downcastSignature,
    downcast,
    name,
    destructorSignature,
    rawDestructor,
  ) => {
    name = AsciiToString(name);
    getActualType = embind__requireFunction(
      getActualTypeSignature,
      getActualType,
    );
    upcast &&= embind__requireFunction(upcastSignature, upcast);
    downcast &&= embind__requireFunction(downcastSignature, downcast);
    rawDestructor = embind__requireFunction(destructorSignature, rawDestructor);
    var legalFunctionName = makeLegalFunctionName(name);
    exposePublicSymbol(legalFunctionName, function() {
      throwUnboundTypeError(`Cannot construct ${name} due to unbound types`, [
        baseClassTypeID,
      ]);
    });
    whenDependentTypesAreResolved(
      [typeID, pointerTypeID, constPointerTypeID],
      baseClassTypeID ? [baseClassTypeID] : [],
      (base) => {
        base = base[0];
        var baseClass;
        var basePrototype;
        if (baseClassTypeID) {
          baseClass = base.registeredClass;
          basePrototype = baseClass.instancePrototype;
        } else basePrototype = ClassHandle.prototype;
        var constructor = createNamedFunction(name, function(...args) {
          if (Object.getPrototypeOf(this) !== instancePrototype) {
            throw new BindingError(`Use 'new' to construct ${name}`);
          }
          if (void 0 === registeredClass.constructor_body) {
            throw new BindingError(`${name} has no accessible constructor`);
          }
          var body = registeredClass.constructor_body[args.length];
          if (void 0 === body) {
            throw new BindingError(
              `Tried to invoke ctor of ${name} with invalid number of parameters (${args.length}) - expected (${
                Object.keys(registeredClass.constructor_body).toString()
              }) parameters instead!`,
            );
          }
          return body.apply(this, args);
        });
        var instancePrototype = Object.create(basePrototype, {
          constructor: { value: constructor },
        });
        constructor.prototype = instancePrototype;
        var registeredClass = new RegisteredClass(
          name,
          constructor,
          instancePrototype,
          rawDestructor,
          baseClass,
          getActualType,
          upcast,
          downcast,
        );
        if (registeredClass.baseClass) {
          registeredClass.baseClass.__derivedClasses ??= [];
          registeredClass.baseClass.__derivedClasses.push(registeredClass);
        }
        var referenceConverter = new RegisteredPointer(
          name,
          registeredClass,
          true,
          false,
          false,
        );
        var pointerConverter = new RegisteredPointer(
          name + "*",
          registeredClass,
          false,
          false,
          false,
        );
        var constPointerConverter = new RegisteredPointer(
          name + " const*",
          registeredClass,
          false,
          true,
          false,
        );
        registeredPointers[typeID] = {
          pointerType: pointerConverter,
          constPointerType: constPointerConverter,
        };
        replacePublicSymbol(legalFunctionName, constructor);
        return [referenceConverter, pointerConverter, constPointerConverter];
      },
    );
  };
  function argsUseStackAlloc(argTypes) {
    for (var i = 1; i < argTypes.length; ++i) {
      if (argTypes[i] !== null && argTypes[i].argStackAlloc) return true;
    }
    return false;
  }
  function checkArgCount(
    numArgs,
    minArgs,
    maxArgs,
    humanName,
    throwBindingError,
  ) {
    if (numArgs < minArgs || numArgs > maxArgs) {
      var argCountMessage = minArgs == maxArgs ? minArgs : `${minArgs} to ${maxArgs}`;
      throwBindingError(
        `function ${humanName} called with ${numArgs} arguments, expected ${argCountMessage}`,
      );
    }
  }
  function getRequiredArgCount(argTypes) {
    var requiredArgCount = argTypes.length - 2;
    for (var i = argTypes.length - 1; i >= 2; --i) {
      if (!argTypes[i].optional) break;
      requiredArgCount--;
    }
    return requiredArgCount;
  }
  var runDestructors = (destructors) => {
    while (destructors.length) {
      var ptr = destructors.pop();
      var del = destructors.pop();
      del(ptr);
    }
  };
  var invokerFunctions = {
    fffn0: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 10) {
        throw new Error(
          humanName
            + "Expected 10 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function() {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        invoker(fn);
      };
    },
    ftfn0: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 10) {
        throw new Error(
          humanName
            + "Expected 10 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function() {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var rv = invoker(fn);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ftfn1: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 11) {
        throw new Error(
          humanName
            + "Expected 11 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var arg0Wired = toArg0Wire(null, arg0);
        var rv = invoker(fn, arg0Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ftfn2: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 12) {
        throw new Error(
          humanName
            + "Expected 12 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var rv = invoker(fn, arg0Wired, arg1Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ftfn3: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 13) {
        throw new Error(
          humanName
            + "Expected 13 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var rv = invoker(fn, arg0Wired, arg1Wired, arg2Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ftfn4: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      toArg3Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 14) {
        throw new Error(
          humanName
            + "Expected 14 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2, arg3) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var arg3Wired = toArg3Wire(null, arg3);
        var rv = invoker(fn, arg0Wired, arg1Wired, arg2Wired, arg3Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ftfn5: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      toArg3Wire,
      toArg4Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 15) {
        throw new Error(
          humanName
            + "Expected 15 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2, arg3, arg4) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var arg3Wired = toArg3Wire(null, arg3);
        var arg4Wired = toArg4Wire(null, arg4);
        var rv = invoker(
          fn,
          arg0Wired,
          arg1Wired,
          arg2Wired,
          arg3Wired,
          arg4Wired,
        );
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    tffn0: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 10) {
        throw new Error(
          humanName
            + "Expected 10 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function() {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        invoker(fn, thisWired);
      };
    },
    tffn1: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 11) {
        throw new Error(
          humanName
            + "Expected 11 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        invoker(fn, thisWired, arg0Wired);
      };
    },
    tffn13: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      toArg3Wire,
      toArg4Wire,
      toArg5Wire,
      toArg6Wire,
      toArg7Wire,
      toArg8Wire,
      toArg9Wire,
      toArg10Wire,
      toArg11Wire,
      toArg12Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 23) {
        throw new Error(
          humanName
            + "Expected 23 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(
        arg0,
        arg1,
        arg2,
        arg3,
        arg4,
        arg5,
        arg6,
        arg7,
        arg8,
        arg9,
        arg10,
        arg11,
        arg12,
      ) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var arg3Wired = toArg3Wire(null, arg3);
        var arg4Wired = toArg4Wire(null, arg4);
        var arg5Wired = toArg5Wire(null, arg5);
        var arg6Wired = toArg6Wire(null, arg6);
        var arg7Wired = toArg7Wire(null, arg7);
        var arg8Wired = toArg8Wire(null, arg8);
        var arg9Wired = toArg9Wire(null, arg9);
        var arg10Wired = toArg10Wire(null, arg10);
        var arg11Wired = toArg11Wire(null, arg11);
        var arg12Wired = toArg12Wire(null, arg12);
        invoker(
          fn,
          thisWired,
          arg0Wired,
          arg1Wired,
          arg2Wired,
          arg3Wired,
          arg4Wired,
          arg5Wired,
          arg6Wired,
          arg7Wired,
          arg8Wired,
          arg9Wired,
          arg10Wired,
          arg11Wired,
          arg12Wired,
        );
      };
    },
    tffn2: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 12) {
        throw new Error(
          humanName
            + "Expected 12 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        invoker(fn, thisWired, arg0Wired, arg1Wired);
      };
    },
    ttfn0: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 10) {
        throw new Error(
          humanName
            + "Expected 10 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function() {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var rv = invoker(fn, thisWired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ttfn1: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 11) {
        throw new Error(
          humanName
            + "Expected 11 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var rv = invoker(fn, thisWired, arg0Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ttfn2: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 12) {
        throw new Error(
          humanName
            + "Expected 12 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var rv = invoker(fn, thisWired, arg0Wired, arg1Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ttfn3: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 13) {
        throw new Error(
          humanName
            + "Expected 13 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var rv = invoker(fn, thisWired, arg0Wired, arg1Wired, arg2Wired);
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ttfn4: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      toArg3Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 14) {
        throw new Error(
          humanName
            + "Expected 14 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2, arg3) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var arg3Wired = toArg3Wire(null, arg3);
        var rv = invoker(
          fn,
          thisWired,
          arg0Wired,
          arg1Wired,
          arg2Wired,
          arg3Wired,
        );
        var ret = fromRetWire(rv);
        return ret;
      };
    },
    ttfn6: function(
      humanName,
      throwBindingError,
      invoker,
      fn,
      runDestructors,
      fromRetWire,
      toClassParamWire,
      toArg0Wire,
      toArg1Wire,
      toArg2Wire,
      toArg3Wire,
      toArg4Wire,
      toArg5Wire,
      checkArgCount,
      minArgs,
      maxArgs,
    ) {
      if (arguments.length !== 16) {
        throw new Error(
          humanName
            + "Expected 16 closure arguments "
            + arguments.length
            + " given.",
        );
      }
      return function(arg0, arg1, arg2, arg3, arg4, arg5) {
        checkArgCount(
          arguments.length,
          minArgs,
          maxArgs,
          humanName,
          throwBindingError,
        );
        var thisWired = toClassParamWire(null, this);
        var arg0Wired = toArg0Wire(null, arg0);
        var arg1Wired = toArg1Wire(null, arg1);
        var arg2Wired = toArg2Wire(null, arg2);
        var arg3Wired = toArg3Wire(null, arg3);
        var arg4Wired = toArg4Wire(null, arg4);
        var arg5Wired = toArg5Wire(null, arg5);
        var rv = invoker(
          fn,
          thisWired,
          arg0Wired,
          arg1Wired,
          arg2Wired,
          arg3Wired,
          arg4Wired,
          arg5Wired,
        );
        var ret = fromRetWire(rv);
        return ret;
      };
    },
  };
  function usesDestructorStack(argTypes) {
    for (var i = 1; i < argTypes.length; ++i) {
      if (argTypes[i]?.usesDestructor) return true;
    }
    return false;
  }
  function craftInvokerFunction(
    humanName,
    argTypes,
    classType,
    cppInvokerFunc,
    cppTargetFunc,
    isAsync,
  ) {
    var argCount = argTypes.length;
    if (argCount < 2) {
      throwBindingError(
        "argTypes array size mismatch! Must at least get return value and receiver (this) types!",
      );
    }
    assert(!isAsync, "async bindings are only supported with JSPI");
    var isClassMethodFunc = argTypes[1] !== null && classType !== null;
    var needsDestructorStack = usesDestructorStack(argTypes);
    var argsNeedStack = argsUseStackAlloc(argTypes);
    var useStackFrame = argsNeedStack && !isAsync && !needsDestructorStack;
    if (argsNeedStack && !useStackFrame) needsDestructorStack = true;
    var returns = !argTypes[0].isVoid;
    var expectedArgCount = argCount - 2;
    var minArgs = getRequiredArgCount(argTypes);
    var retType = argTypes[0];
    var instType = argTypes[1];
    var closureArgs = [
      humanName,
      throwBindingError,
      cppInvokerFunc,
      cppTargetFunc,
      runDestructors,
      retType.fromWireType.bind(retType),
      instType?.toWireType.bind(instType),
    ];
    if (useStackFrame) closureArgs.push(stackSave, stackRestore);
    for (var i = 2; i < argCount; ++i) {
      var argType = argTypes[i];
      closureArgs.push(argType.toWireType.bind(argType));
    }
    closureArgs.push(checkArgCount, minArgs, expectedArgCount);
    var cleanupMode = useStackFrame ? "s" : needsDestructorStack ? "d" : "n";
    var signature = `${isClassMethodFunc ? "t" : "f"}${returns ? "t" : "f"}${
      isAsync ? "t" : "f"
    }${cleanupMode}${expectedArgCount}`;
    var invokerFactory = invokerFunctions[signature];
    assert(
      invokerFactory,
      `Missing embind invoker for signature: ${signature}`,
    );
    var invokerFn = invokerFactory(...closureArgs);
    return createNamedFunction(humanName, invokerFn);
  }
  var getFunctionName = (signature) => {
    signature = signature.trim();
    const argsIndex = signature.indexOf("(");
    if (argsIndex === -1) return signature;
    assert(
      signature.endsWith(")"),
      "Parentheses for argument names should match.",
    );
    return signature.slice(0, argsIndex);
  };
  var heap32VectorToArray = (count, firstElement) => {
    var array = [];
    for (var i = 0; i < count; i++) {
      array.push((growMemViews(), HEAPU32)[(firstElement + i * 4) >> 2]);
    }
    return array;
  };
  var __embind_register_class_class_function = (
    classTypeID,
    methodName,
    argCount,
    rawArgTypesAddr,
    invokerSignature,
    rawInvoker,
    fn,
    isAsync,
  ) => {
    var argTypeIDs = heap32VectorToArray(argCount, rawArgTypesAddr);
    methodName = AsciiToString(methodName);
    methodName = getFunctionName(methodName);
    rawInvoker = embind__requireFunction(invokerSignature, rawInvoker, isAsync);
    whenDependentTypesAreResolved([], [classTypeID], (classType) => {
      classType = classType[0];
      var humanName = `${classType.name}.${methodName}`;
      function unboundTypesHandler() {
        throwUnboundTypeError(
          `Cannot call ${humanName} due to unbound types`,
          argTypeIDs,
        );
      }
      if (methodName.startsWith("@@")) {
        methodName = Symbol[methodName.substring(2)];
      }
      var proto = classType.registeredClass.constructor;
      if (void 0 === proto[methodName]) {
        unboundTypesHandler.argCount = argCount - 1;
        proto[methodName] = unboundTypesHandler;
      } else {
        ensureOverloadTable(proto, methodName, humanName);
        proto[methodName].overloadTable[argCount - 1] = unboundTypesHandler;
      }
      whenDependentTypesAreResolved([], argTypeIDs, (argTypes) => {
        var invokerArgsArray = [argTypes[0], null].concat(argTypes.slice(1));
        var func = craftInvokerFunction(
          humanName,
          invokerArgsArray,
          null,
          rawInvoker,
          fn,
          isAsync,
        );
        if (void 0 === proto[methodName].overloadTable) {
          func.argCount = argCount - 1;
          proto[methodName] = func;
        } else proto[methodName].overloadTable[argCount - 1] = func;
        if (classType.registeredClass.__derivedClasses) {
          for (const derivedClass of classType.registeredClass.__derivedClasses) {
            derivedClass.constructor[methodName] ??= func;
          }
        }
        return [];
      });
      return [];
    });
  };
  var __embind_register_class_constructor = (
    classTypeID,
    argCount,
    rawArgTypesAddr,
    invokerSignature,
    invoker,
    rawConstructor,
  ) => {
    assert(argCount > 0);
    var argTypeIDs = heap32VectorToArray(argCount, rawArgTypesAddr);
    invoker = embind__requireFunction(invokerSignature, invoker);
    whenDependentTypesAreResolved([], [classTypeID], (classType) => {
      classType = classType[0];
      var humanName = `constructor ${classType.name}`;
      if (void 0 === classType.registeredClass.constructor_body) {
        classType.registeredClass.constructor_body = [];
      }
      if (void 0 !== classType.registeredClass.constructor_body[argCount - 1]) {
        throw new BindingError(
          `Cannot register multiple constructors with identical number of parameters (${
            argCount - 1
          }) for class '${classType.name}'! Overload resolution is currently only performed using the parameter count, not actual type info!`,
        );
      }
      classType.registeredClass.constructor_body[argCount - 1] = () => {
        throwUnboundTypeError(
          `Cannot construct ${classType.name} due to unbound types`,
          argTypeIDs,
        );
      };
      whenDependentTypesAreResolved([], argTypeIDs, (argTypes) => {
        argTypes.splice(1, 0, null);
        classType.registeredClass.constructor_body[argCount - 1] = craftInvokerFunction(
          humanName,
          argTypes,
          null,
          invoker,
          rawConstructor,
        );
        return [];
      });
      return [];
    });
  };
  var __embind_register_class_function = (
    classTypeID,
    methodName,
    argCount,
    rawArgTypesAddr,
    invokerSignature,
    rawInvoker,
    context,
    isPureVirtual,
    isAsync,
  ) => {
    var argTypeIDs = heap32VectorToArray(argCount, rawArgTypesAddr);
    methodName = AsciiToString(methodName);
    methodName = getFunctionName(methodName);
    rawInvoker = embind__requireFunction(invokerSignature, rawInvoker, isAsync);
    whenDependentTypesAreResolved([], [classTypeID], (classType) => {
      classType = classType[0];
      var humanName = `${classType.name}.${methodName}`;
      if (methodName.startsWith("@@")) {
        methodName = Symbol[methodName.substring(2)];
      }
      if (isPureVirtual) {
        classType.registeredClass.pureVirtualFunctions.push(methodName);
      }
      function unboundTypesHandler() {
        throwUnboundTypeError(
          `Cannot call ${humanName} due to unbound types`,
          argTypeIDs,
        );
      }
      var proto = classType.registeredClass.instancePrototype;
      var method = proto[methodName];
      if (
        void 0 === method
        || (void 0 === method.overloadTable
          && method.className !== classType.name
          && method.argCount === argCount - 2)
      ) {
        unboundTypesHandler.argCount = argCount - 2;
        unboundTypesHandler.className = classType.name;
        proto[methodName] = unboundTypesHandler;
      } else {
        ensureOverloadTable(proto, methodName, humanName);
        proto[methodName].overloadTable[argCount - 2] = unboundTypesHandler;
      }
      whenDependentTypesAreResolved([], argTypeIDs, (argTypes) => {
        var memberFunction = craftInvokerFunction(
          humanName,
          argTypes,
          classType,
          rawInvoker,
          context,
          isAsync,
        );
        if (void 0 === proto[methodName].overloadTable) {
          memberFunction.argCount = argCount - 2;
          proto[methodName] = memberFunction;
        } else proto[methodName].overloadTable[argCount - 2] = memberFunction;
        return [];
      });
      return [];
    });
  };
  var __emval_decref = (handle) => {
    if (handle > 9 && 0 === --emval_handles[handle + 1]) {
      assert(emval_handles[handle] !== void 0, "decref for unallocated handle");
      emval_handles[handle];
      emval_handles[handle] = void 0;
      emval_freelist.push(handle);
    }
  };
  var EmValType = {
    name: "emscripten::val",
    fromWireType: (handle) => {
      var rv = Emval.toValue(handle);
      __emval_decref(handle);
      return rv;
    },
    toWireType: (destructors, value) => Emval.toHandle(value),
    readValueFromPointer: readPointer,
  };
  var __embind_register_emval = (typeID) => registerType(typeID, EmValType);
  var HEAPF32;
  var floatReadValueFromPointer = (name, width) => {
    switch (width) {
      case 4:
        return function(pointer) {
          return this.fromWireType((growMemViews(), HEAPF32)[pointer >> 2]);
        };
      case 8:
        return function(pointer) {
          return this.fromWireType((growMemViews(), HEAPF64)[pointer >> 3]);
        };
      default:
        throw new TypeError(`invalid float width (${width}): ${name}`);
    }
  };
  var __embind_register_float = (typeID, name, size) => {
    name = AsciiToString(name);
    registerType(typeID, {
      name,
      fromWireType: (value) => value,
      toWireType: (destructors, value) => {
        if (typeof value !== "number" && typeof value !== "boolean") {
          throw new TypeError(`Cannot convert ${embindRepr(value)} to ${name}`);
        }
        return value;
      },
      readValueFromPointer: floatReadValueFromPointer(name, size),
    });
  };
  var __embind_register_integer = (typeID, name, size, minRange, maxRange) => {
    name = AsciiToString(name);
    const isUnsignedType = minRange === 0;
    let fromWireType = (value) => value;
    if (isUnsignedType) {
      var bitshift = 32 - 8 * size;
      fromWireType = (value) => (value << bitshift) >>> bitshift;
      maxRange = fromWireType(maxRange);
    }
    registerType(typeID, {
      name,
      fromWireType,
      toWireType: (destructors, value) => {
        if (typeof value !== "number" && typeof value !== "boolean") {
          throw new TypeError(
            `Cannot convert "${embindRepr(value)}" to ${name}`,
          );
        }
        assertIntegerRange(name, value, minRange, maxRange);
        return value;
      },
      readValueFromPointer: integerReadValueFromPointer(
        name,
        size,
        minRange !== 0,
      ),
    });
  };
  var __embind_register_memory_view = (typeID, dataTypeIndex, name) => {
    var typeMapping = [
      Int8Array,
      Uint8Array,
      Int16Array,
      Uint16Array,
      Int32Array,
      Uint32Array,
      Float32Array,
      Float64Array,
      Uint8ClampedArray,
      BigInt64Array,
      BigUint64Array,
    ];
    var TA = typeMapping[dataTypeIndex];
    function decodeMemoryView(handle) {
      var size = (growMemViews(), HEAPU32)[handle >> 2];
      var data = (growMemViews(), HEAPU32)[(handle + 4) >> 2];
      return new TA((growMemViews(), HEAP8).buffer, data, size);
    }
    name = AsciiToString(name);
    registerType(
      typeID,
      {
        name,
        fromWireType: decodeMemoryView,
        readValueFromPointer: decodeMemoryView,
      },
      { ignoreDuplicateRegistrations: true },
    );
  };
  var EmValOptionalType = Object.assign({ optional: true }, EmValType);
  var __embind_register_optional = (optionalTypeID) => {
    registerType(optionalTypeID, EmValOptionalType);
  };
  var stringToUTF8 = (str, outPtr, maxBytesToWrite) => {
    assert(
      typeof maxBytesToWrite === "number",
      "stringToUTF8 requires a third parameter that specifies the length of the output buffer",
    );
    return stringToUTF8Array(
      str,
      (growMemViews(), HEAPU8),
      outPtr,
      maxBytesToWrite,
    );
  };
  var __embind_register_std_string = (typeID, name) => {
    name = AsciiToString(name);
    registerType(typeID, {
      name,
      fromWireType(value) {
        var length = (growMemViews(), HEAPU32)[value >> 2];
        var payload = value + 4;
        var str;
        if (true) str = UTF8ToString(payload, length, true);
        else {
          str = "";
          for (var i = 0; i < length; ++i) {
            str += String.fromCharCode((growMemViews(), HEAPU8)[payload + i]);
          }
        }
        _free(value);
        return str;
      },
      toWireType(destructors, value) {
        if (value instanceof ArrayBuffer) value = new Uint8Array(value);
        var length;
        var valueIsOfTypeString = typeof value === "string";
        if (
          !(
            valueIsOfTypeString
            || (ArrayBuffer.isView(value) && value.BYTES_PER_ELEMENT == 1)
          )
        ) {
          throwBindingError("Cannot pass non-string to std::string");
        }
        if ((true, valueIsOfTypeString)) length = lengthBytesUTF8(value);
        else length = value.length;
        var base = _malloc(4 + length + 1);
        var ptr = base + 4;
        (growMemViews(), HEAPU32)[base >> 2] = length;
        if (valueIsOfTypeString) {
          if (true) stringToUTF8(value, ptr, length + 1);
          else {
            for (var i = 0; i < length; ++i) {
              var charCode = value.charCodeAt(i);
              if (charCode > 255) {
                _free(base);
                throwBindingError(
                  "String has UTF-16 code units that do not fit in 8 bits",
                );
              }
              (growMemViews(), HEAPU8)[ptr + i] = charCode;
            }
          }
        } else (growMemViews(), HEAPU8).set(value, ptr);
        return base;
      },
      readValueFromPointer: readPointer,
    });
  };
  var UTF16Decoder = globalThis.TextDecoder
    ? new TextDecoder("utf-16le")
    : void 0;
  var UTF16ToString = (ptr, maxBytesToRead, ignoreNul) => {
    assert(
      ptr % 2 == 0,
      "pointer passed to UTF16ToString must be 2-byte aligned",
    );
    var idx = ptr >> 1;
    var endIdx = findStringEnd(
      (growMemViews(), HEAPU16),
      idx,
      maxBytesToRead / 2,
      ignoreNul,
    );
    if (endIdx - idx > 16 && UTF16Decoder) {
      return UTF16Decoder.decode((growMemViews(), HEAPU16).slice(idx, endIdx));
    }
    var str = "";
    for (var i = idx; i < endIdx; ++i) {
      var codeUnit = (growMemViews(), HEAPU16)[i];
      str += String.fromCharCode(codeUnit);
    }
    return str;
  };
  var UTF32ToString = (ptr, maxBytesToRead, ignoreNul) => {
    assert(
      ptr % 4 == 0,
      "pointer passed to UTF32ToString must be 2-byte aligned",
    );
    var str = "";
    var startIdx = ptr >> 2;
    for (var i = 0; !(i >= maxBytesToRead / 4); i++) {
      var utf32 = (growMemViews(), HEAPU32)[startIdx + i];
      if (!utf32 && !ignoreNul) break;
      str += String.fromCodePoint(utf32);
    }
    return str;
  };
  var lengthBytesUTF16 = (str) => str.length * 2;
  var lengthBytesUTF32 = (str) => {
    var len = 0;
    for (var i = 0; i < str.length; ++i) {
      var codePoint = str.codePointAt(i);
      if (codePoint > 65535) i++;
      len += 4;
    }
    return len;
  };
  var stringToUTF16 = (str, outPtr, maxBytesToWrite = 2147483647) => {
    assert(
      outPtr % 2 == 0,
      "pointer passed to stringToUTF16 must be 2-byte aligned",
    );
    assert(
      typeof maxBytesToWrite === "number",
      "stringToUTF16 requires a third parameter that specifies the length of the output buffer",
    );
    if (maxBytesToWrite < 2) return 0;
    maxBytesToWrite -= 2;
    var startPtr = outPtr;
    var numCharsToWrite = maxBytesToWrite < str.length * 2 ? maxBytesToWrite / 2 : str.length;
    for (var i = 0; i < numCharsToWrite; ++i) {
      var codeUnit = str.charCodeAt(i);
      (growMemViews(), HEAP16)[outPtr >> 1] = codeUnit;
      outPtr += 2;
    }
    (growMemViews(), HEAP16)[outPtr >> 1] = 0;
    return outPtr - startPtr;
  };
  var stringToUTF32 = (str, outPtr, maxBytesToWrite = 2147483647) => {
    assert(
      outPtr % 4 == 0,
      "pointer passed to stringToUTF32 must be 4-byte aligned",
    );
    assert(
      typeof maxBytesToWrite === "number",
      "stringToUTF32 requires a third parameter that specifies the length of the output buffer",
    );
    if (maxBytesToWrite < 4) return 0;
    var startPtr = outPtr;
    var endPtr = startPtr + maxBytesToWrite - 4;
    for (var i = 0; i < str.length; ++i) {
      var codePoint = str.codePointAt(i);
      if (codePoint > 65535) i++;
      (growMemViews(), HEAP32)[outPtr >> 2] = codePoint;
      outPtr += 4;
      if (outPtr + 4 > endPtr) break;
    }
    (growMemViews(), HEAP32)[outPtr >> 2] = 0;
    return outPtr - startPtr;
  };
  var __embind_register_std_wstring = (typeID, charSize, name) => {
    name = AsciiToString(name);
    var decodeString, encodeString, lengthBytesUTF;
    if (charSize === 2) {
      decodeString = UTF16ToString;
      encodeString = stringToUTF16;
      lengthBytesUTF = lengthBytesUTF16;
    } else {
      assert(
        charSize === 4,
        "only 2-byte and 4-byte strings are currently supported",
      );
      decodeString = UTF32ToString;
      encodeString = stringToUTF32;
      lengthBytesUTF = lengthBytesUTF32;
    }
    registerType(typeID, {
      name,
      fromWireType: (value) => {
        var length = (growMemViews(), HEAPU32)[value >> 2];
        var str = decodeString(value + 4, length * charSize, true);
        _free(value);
        return str;
      },
      toWireType: (destructors, value) => {
        if (!(typeof value === "string")) {
          throwBindingError(
            `Cannot pass non-string to C++ string type ${name}`,
          );
        }
        var length = lengthBytesUTF(value);
        var ptr = _malloc(4 + length + charSize);
        (growMemViews(), HEAPU32)[ptr >> 2] = length / charSize;
        encodeString(value, ptr + 4, length + charSize);
        return ptr;
      },
      readValueFromPointer: readPointer,
    });
  };
  var __embind_register_user_type_definition = (typeID) => {
    __embind_register_emval(typeID);
  };
  var __embind_register_void = (typeID, name) => {
    name = AsciiToString(name);
    registerType(typeID, {
      isVoid: true,
      name,
      fromWireType: () => {},
      toWireType: () => {},
    });
  };
  var __emscripten_init_main_thread_js = (tb) => {
    var can_block = !ENVIRONMENT_IS_WEB;
    try {
      Atomics.wait((growMemViews(), HEAP32), 0, 0, 0);
      can_block = true;
    } catch (e) {}
    __emscripten_thread_init(
      tb,
      !ENVIRONMENT_IS_WORKER,
      1,
      can_block,
      2097152,
      false,
    );
    PThread.threadInitTLS();
  };
  var __emscripten_notify_mailbox_postmessage = (
    targetThread,
    currThreadId,
  ) => {
    if (targetThread == currThreadId) setTimeout(checkMailbox);
    else if (ENVIRONMENT_IS_PTHREAD) postMessage({ targetThread, cmd: 4 });
    else {
      var worker = PThread.pthreads[targetThread];
      if (!worker) {
        err(
          `Cannot send message to thread with ID ${targetThread}, unknown thread ID!`,
        );
        return;
      }
      worker.postMessage({ cmd: 4 });
    }
  };
  var proxiedJSCallArgs = [];
  var __emscripten_receive_on_main_thread_js = (
    funcIndex,
    emAsmAddr,
    callingThread,
    bufSize,
    args,
    ctx,
    ctxArgs,
  ) => {
    proxiedJSCallArgs.length = 0;
    var b = args >> 3;
    var end = (args + bufSize) >> 3;
    while (b < end) {
      var arg;
      if ((growMemViews(), HEAP64)[b++]) arg = (growMemViews(), HEAP64)[b++];
      else arg = (growMemViews(), HEAPF64)[b++];
      proxiedJSCallArgs.push(arg);
    }
    var func = emAsmAddr
      ? ASM_CONSTS[emAsmAddr]
      : proxiedFunctionTable[funcIndex];
    assert(!(funcIndex && emAsmAddr));
    assert(
      func.length == proxiedJSCallArgs.length,
      "Call args mismatch in _emscripten_receive_on_main_thread_js",
    );
    PThread.currentProxiedOperationCallerThread = callingThread;
    var rtn = func(...proxiedJSCallArgs);
    PThread.currentProxiedOperationCallerThread = 0;
    var coerceRtn = (rtn) => rtn;
    if (ctx) {
      Promise.resolve(rtn).then(
        (resolvedRtn) =>
          __emscripten_run_js_on_main_thread_done(
            ctx,
            ctxArgs,
            coerceRtn(resolvedRtn),
            true,
          ),
        () => __emscripten_run_js_on_main_thread_done(ctx, ctxArgs, 0, false),
      );
      return;
    }
    rtn = coerceRtn(rtn);
    assert(typeof rtn !== "bigint");
    return rtn;
  };
  var __emscripten_thread_cleanup = (thread) => {
    if (!ENVIRONMENT_IS_PTHREAD) cleanupThread(thread);
    else postMessage({ cmd: 6, thread });
  };
  var __emscripten_thread_set_strongref = () => {};
  var __emscripten_throw_longjmp = () => {
    throw new EmscriptenSjLj();
  };
  var emval_methodCallers = [];
  var emval_addMethodCaller = (caller) => {
    var id = emval_methodCallers.length;
    emval_methodCallers.push(caller);
    return id;
  };
  var emval_returnValue = (toReturnWire, destructorsRef, handle) => {
    var destructors = [];
    var result = toReturnWire(destructors, handle);
    if (destructors.length) {
      (growMemViews(), HEAPU32)[destructorsRef >> 2] = Emval.toHandle(destructors);
    }
    return result;
  };
  var emval_symbols = {};
  var getStringOrSymbol = (address) => {
    var symbol = emval_symbols[address];
    if (symbol === void 0) return AsciiToString(address);
    return symbol;
  };
  var emval_invokerFunctions = {
    "0t1": (toReturnWire, argFromPtr0) => (handle, methodName, destructorsRef, args) =>
      emval_returnValue(
        toReturnWire,
        destructorsRef,
        Emval.toValue(handle)(argFromPtr0(args)),
      ),
    "1f1": (argFromPtr0) => (handle, methodName, destructorsRef, args) => {
      Emval.toValue(handle)[getStringOrSymbol(methodName)](argFromPtr0(args));
    },
    "1f2": (argFromPtr0, argFromPtr1) => (handle, methodName, destructorsRef, args) => {
      Emval.toValue(handle)[getStringOrSymbol(methodName)](
        argFromPtr0(args),
        argFromPtr1(args + 8),
      );
    },
    "1t0": (toReturnWire) => (handle, methodName, destructorsRef) =>
      emval_returnValue(
        toReturnWire,
        destructorsRef,
        Emval.toValue(handle)[getStringOrSymbol(methodName)](),
      ),
    "1t1": (toReturnWire, argFromPtr0) => (handle, methodName, destructorsRef, args) =>
      emval_returnValue(
        toReturnWire,
        destructorsRef,
        Emval.toValue(handle)[getStringOrSymbol(methodName)](
          argFromPtr0(args),
        ),
      ),
    "1t2": (toReturnWire, argFromPtr0, argFromPtr1) => (handle, methodName, destructorsRef, args) =>
      emval_returnValue(
        toReturnWire,
        destructorsRef,
        Emval.toValue(handle)[getStringOrSymbol(methodName)](
          argFromPtr0(args),
          argFromPtr1(args + 8),
        ),
      ),
    "2t1": (toReturnWire, argFromPtr0) => (handle, methodName, destructorsRef, args) =>
      emval_returnValue(
        toReturnWire,
        destructorsRef,
        new (Emval.toValue(handle))(argFromPtr0(args)),
      ),
    "3t1": (toReturnWire, argFromPtr0) => (handle, methodName, destructorsRef, args) =>
      emval_returnValue(toReturnWire, destructorsRef, argFromPtr0(args)),
  };
  var requireRegisteredType = (typeID, humanName) => {
    var impl = registeredTypes[typeID];
    if (void 0 === impl) {
      throwBindingError(`${humanName} has unknown type ${getTypeName(typeID)}`);
    }
    return impl;
  };
  var emval_lookupTypes = (argCount, argTypes) => {
    var a = new Array(argCount);
    for (var i = 0; i < argCount; ++i) {
      a[i] = requireRegisteredType(
        (growMemViews(), HEAPU32)[(argTypes + i * 4) >> 2],
        `parameter ${i}`,
      );
    }
    return a;
  };
  var __emval_create_invoker = (argCount, argTypesPtr, kind) => {
    var [retType, ...argTypes] = emval_lookupTypes(argCount, argTypesPtr);
    var argFromPtr = argTypes.map((type) => type.readValueFromPointer.bind(type));
    argCount--;
    var signature = `${kind}${retType.isVoid ? "f" : "t"}${argCount}`;
    var invokerFactory = emval_invokerFunctions[signature];
    assert(invokerFactory, `Missing emval invoker for signature: ${signature}`);
    var closureArgs = retType.isVoid
      ? argFromPtr
      : [retType.toWireType.bind(retType), ...argFromPtr];
    var invokerFunction = invokerFactory(...closureArgs);
    var functionName = `methodCaller<(${argTypes.map((t) => t.name)}) => ${retType.name}>`;
    return emval_addMethodCaller(
      createNamedFunction(functionName, invokerFunction),
    );
  };
  var __emval_get_global = (name) => {
    if (!name) return Emval.toHandle(globalThis);
    name = getStringOrSymbol(name);
    return Emval.toHandle(globalThis[name]);
  };
  var __emval_get_property = (handle, key) => {
    handle = Emval.toValue(handle);
    key = Emval.toValue(key);
    return Emval.toHandle(handle[key]);
  };
  var __emval_incref = (handle) => {
    if (handle > 9) emval_handles[handle + 1] += 1;
  };
  var __emval_invoke = (caller, handle, methodName, destructorsRef, args) =>
    emval_methodCallers[caller](handle, methodName, destructorsRef, args);
  var __emval_new_array = () => Emval.toHandle([]);
  var __emval_new_cstring = (v) => Emval.toHandle(getStringOrSymbol(v));
  var __emval_new_object = () => Emval.toHandle({});
  var __emval_run_destructors = (handle) => {
    var destructors = Emval.toValue(handle);
    runDestructors(destructors);
    __emval_decref(handle);
  };
  var __emval_set_property = (handle, key, value) => {
    handle = Emval.toValue(handle);
    key = Emval.toValue(key);
    value = Emval.toValue(value);
    handle[key] = value;
  };
  var __emval_typeof = (handle) => {
    handle = Emval.toValue(handle);
    return Emval.toHandle(typeof handle);
  };
  var bigintToI53Checked = (num) => num < -9007199254740992 || num > 9007199254740992 ? NaN : Number(num);
  var MONTH_DAYS_LEAP_CUMULATIVE = [
    0,
    31,
    60,
    91,
    121,
    152,
    182,
    213,
    244,
    274,
    305,
    335,
  ];
  var MONTH_DAYS_REGULAR_CUMULATIVE = [
    0,
    31,
    59,
    90,
    120,
    151,
    181,
    212,
    243,
    273,
    304,
    334,
  ];
  var isLeapYear = (year) => year % 4 === 0 && (year % 100 !== 0 || year % 400 === 0);
  var ydayFromDate = (date) => {
    var leap = isLeapYear(date.getFullYear());
    var monthDaysCumulative = leap
      ? MONTH_DAYS_LEAP_CUMULATIVE
      : MONTH_DAYS_REGULAR_CUMULATIVE;
    var yday = monthDaysCumulative[date.getMonth()] + date.getDate() - 1;
    return yday;
  };
  function __localtime_js(time, tmPtr) {
    time = bigintToI53Checked(time);
    var date = new Date(time * 1e3);
    if (isNaN(date.getTime())) return 1;
    (growMemViews(), HEAP32)[tmPtr >> 2] = date.getSeconds();
    (growMemViews(), HEAP32)[(tmPtr + 4) >> 2] = date.getMinutes();
    (growMemViews(), HEAP32)[(tmPtr + 8) >> 2] = date.getHours();
    (growMemViews(), HEAP32)[(tmPtr + 12) >> 2] = date.getDate();
    (growMemViews(), HEAP32)[(tmPtr + 16) >> 2] = date.getMonth();
    (growMemViews(), HEAP32)[(tmPtr + 20) >> 2] = date.getFullYear() - 1900;
    (growMemViews(), HEAP32)[(tmPtr + 24) >> 2] = date.getDay();
    var yday = ydayFromDate(date) | 0;
    (growMemViews(), HEAP32)[(tmPtr + 28) >> 2] = yday;
    (growMemViews(), HEAP32)[(tmPtr + 36) >> 2] = -date.getTimezoneOffset() * 60;
    var start = new Date(date.getFullYear(), 0, 1);
    var summerOffset = new Date(date.getFullYear(), 6, 1).getTimezoneOffset();
    var winterOffset = start.getTimezoneOffset();
    var dst = (summerOffset != winterOffset
      && date.getTimezoneOffset() == Math.min(winterOffset, summerOffset)) | 0;
    (growMemViews(), HEAP32)[(tmPtr + 32) >> 2] = dst;
    return 0;
  }
  function __mmap_js(len, prot, flags, fd, offset, allocated, addr) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(
        13,
        0,
        1,
        len,
        prot,
        flags,
        fd,
        offset,
        allocated,
        addr,
      );
    }
    offset = bigintToI53Checked(offset);
    try {
      assert(!isNaN(offset));
      var stream = SYSCALLS.getStreamFromFD(fd);
      var res = FS.mmap(stream, len, offset, prot, flags);
      var ptr = res.ptr;
      (growMemViews(), HEAP32)[allocated >> 2] = res.allocated;
      (growMemViews(), HEAPU32)[addr >> 2] = ptr;
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  function __munmap_js(addr, len, prot, flags, fd, offset) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(14, 0, 1, addr, len, prot, flags, fd, offset);
    }
    offset = bigintToI53Checked(offset);
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      if (prot & PROT_WRITE) SYSCALLS.doMsync(addr, stream, len, flags, offset);
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return -e.errno;
    }
  }
  var __tzset_js = (timezone, daylight, std_name, dst_name) => {
    var currentYear = new Date().getFullYear();
    var winter = new Date(currentYear, 0, 1);
    var summer = new Date(currentYear, 6, 1);
    var winterOffset = winter.getTimezoneOffset();
    var summerOffset = summer.getTimezoneOffset();
    var stdTimezoneOffset = Math.max(winterOffset, summerOffset);
    (growMemViews(), HEAPU32)[timezone >> 2] = stdTimezoneOffset * 60;
    (growMemViews(), HEAP32)[daylight >> 2] = Number(
      winterOffset != summerOffset,
    );
    var extractZone = (timezoneOffset) => {
      var sign = timezoneOffset >= 0 ? "-" : "+";
      var absOffset = Math.abs(timezoneOffset);
      var hours = String(Math.floor(absOffset / 60)).padStart(2, "0");
      var minutes = String(absOffset % 60).padStart(2, "0");
      return `UTC${sign}${hours}${minutes}`;
    };
    var winterName = extractZone(winterOffset);
    var summerName = extractZone(summerOffset);
    assert(winterName);
    assert(summerName);
    assert(
      lengthBytesUTF8(winterName) <= 16,
      `timezone name truncated to fit in TZNAME_MAX (${winterName})`,
    );
    assert(
      lengthBytesUTF8(summerName) <= 16,
      `timezone name truncated to fit in TZNAME_MAX (${summerName})`,
    );
    if (summerOffset < winterOffset) {
      stringToUTF8(winterName, std_name, 17);
      stringToUTF8(summerName, dst_name, 17);
    } else {
      stringToUTF8(winterName, dst_name, 17);
      stringToUTF8(summerName, std_name, 17);
    }
  };
  const __WASI_CLOCKID_REALTIME = 0;
  var checkWasiClock = (clock_id) => clock_id >= __WASI_CLOCKID_REALTIME && clock_id <= 3;
  const nowIsMonotonic = 1;
  var _emscripten_date_now = () => Date.now();
  var timeOrigin = performance.timeOrigin;
  var _emscripten_get_now = () => timeOrigin + performance.now();
  function _clock_time_get(clk_id, ignored_precision, ptime) {
    ignored_precision = bigintToI53Checked(ignored_precision);
    if (!checkWasiClock(clk_id)) return EINVAL;
    var now;
    if (clk_id === __WASI_CLOCKID_REALTIME) now = _emscripten_date_now();
    else if (nowIsMonotonic) now = _emscripten_get_now();
    else return ENOSYS;
    var nsec = Math.round(now * 1e6);
    (growMemViews(), HEAP64)[ptime >> 3] = BigInt(nsec);
    return 0;
  }
  var readEmAsmArgsArray = [];
  var readEmAsmArgs = (sigPtr, buf) => {
    assert(Array.isArray(readEmAsmArgsArray));
    assert(buf % 16 == 0);
    readEmAsmArgsArray.length = 0;
    var ch;
    while ((ch = (growMemViews(), HEAPU8)[sigPtr++])) {
      var chr = String.fromCharCode(ch);
      var validChars = ["d", "f", "i", "p"];
      validChars.push("j");
      assert(
        validChars.includes(chr),
        `Invalid character ${ch}("${chr}") in readEmAsmArgs! Use only [${validChars}], and do not specify "v" for void return argument.`,
      );
      var wide = ch != 105;
      wide &= ch != 112;
      buf += wide && buf % 8 ? 4 : 0;
      readEmAsmArgsArray.push(
        ch == 112
          ? (growMemViews(), HEAPU32)[buf >> 2]
          : ch == 106
          ? (growMemViews(), HEAP64)[buf >> 3]
          : ch == 105
          ? (growMemViews(), HEAP32)[buf >> 2]
          : (growMemViews(), HEAPF64)[buf >> 3],
      );
      buf += wide ? 8 : 4;
    }
    return readEmAsmArgsArray;
  };
  var runEmAsmFunction = (code, sigPtr, argbuf) => {
    var args = readEmAsmArgs(sigPtr, argbuf);
    assert(
      hasOwn(ASM_CONSTS, code),
      `No EM_ASM constant found at address ${code}.  The loaded WebAssembly file is likely out of sync with the generated JavaScript.`,
    );
    return ASM_CONSTS[code](...args);
  };
  var _emscripten_asm_const_int = (code, sigPtr, argbuf) => runEmAsmFunction(code, sigPtr, argbuf);
  var _emscripten_check_blocking_allowed = () => {
    if (ENVIRONMENT_IS_WORKER) return;
    warnOnce(
      "Blocking on the main thread is very dangerous, see https://emscripten.org/docs/porting/pthreads.html#blocking-on-the-main-browser-thread",
    );
  };
  var _emscripten_err = (str) => err(UTF8ToString(str));
  var runtimeKeepalivePush = () => {
    runtimeKeepaliveCounter += 1;
  };
  var _emscripten_exit_with_live_runtime = () => {
    runtimeKeepalivePush();
    throw "unwind";
  };
  var getHeapMax = () => 268435456;
  var _emscripten_get_heap_max = () => getHeapMax();
  var _emscripten_num_logical_cores = () => navigator["hardwareConcurrency"];
  var growMemory = (size) => {
    var oldHeapSize = wasmMemory.buffer.byteLength;
    var pages = ((size - oldHeapSize + 65535) / 65536) | 0;
    try {
      wasmMemory.grow(pages);
      updateMemoryViews();
      return 1;
    } catch (e) {
      err(
        `growMemory: Attempted to grow heap from ${oldHeapSize} bytes to ${size} bytes, but got error: ${e}`,
      );
    }
  };
  var _emscripten_resize_heap = (requestedSize) => {
    var oldSize = (growMemViews(), HEAPU8).length;
    requestedSize >>>= 0;
    if (requestedSize <= oldSize) return false;
    var maxHeapSize = getHeapMax();
    if (requestedSize > maxHeapSize) {
      err(
        `Cannot enlarge memory, requested ${requestedSize} bytes, but the limit is ${maxHeapSize} bytes!`,
      );
      return false;
    }
    for (var cutDown = 1; cutDown <= 4; cutDown *= 2) {
      var overGrownHeapSize = oldSize * (1 + 0.2 / cutDown);
      overGrownHeapSize = Math.min(
        overGrownHeapSize,
        requestedSize + 100663296,
      );
      var newSize = Math.min(
        maxHeapSize,
        alignMemory(Math.max(requestedSize, overGrownHeapSize), 65536),
      );
      var replacement = growMemory(newSize);
      if (replacement) return true;
    }
    err(
      `Failed to grow the heap from ${oldSize} bytes to ${newSize} bytes, not enough memory!`,
    );
    return false;
  };
  var ENV = {};
  var getExecutableName = () => thisProgram;
  var getEnvStrings = () => {
    if (!getEnvStrings.strings) {
      var lang = (globalThis.navigator?.language ?? "C").replace("-", "_") + ".UTF-8";
      var env = {
        USER: "web_user",
        LOGNAME: "web_user",
        PATH: "/",
        PWD: "/",
        HOME: "/home/web_user",
        LANG: lang,
        _: getExecutableName(),
      };
      for (var x in ENV) {
        if (ENV[x] === void 0) delete env[x];
        else env[x] = ENV[x];
      }
      var strings = [];
      for (var x in env) strings.push(`${x}=${env[x]}`);
      getEnvStrings.strings = strings;
    }
    return getEnvStrings.strings;
  };
  function _environ_get(__environ, environ_buf) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(15, 0, 1, __environ, environ_buf);
    }
    var bufSize = 0;
    var envp = 0;
    for (var string of getEnvStrings()) {
      var ptr = environ_buf + bufSize;
      (growMemViews(), HEAPU32)[(__environ + envp) >> 2] = ptr;
      bufSize += stringToUTF8(string, ptr, 1 / 0) + 1;
      envp += 4;
    }
    return 0;
  }
  function _environ_sizes_get(penviron_count, penviron_buf_size) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(16, 0, 1, penviron_count, penviron_buf_size);
    }
    var strings = getEnvStrings();
    (growMemViews(), HEAPU32)[penviron_count >> 2] = strings.length;
    var bufSize = 0;
    for (var string of strings) bufSize += lengthBytesUTF8(string) + 1;
    (growMemViews(), HEAPU32)[penviron_buf_size >> 2] = bufSize;
    return 0;
  }
  function _fd_close(fd) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(17, 0, 1, fd);
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      FS.close(stream);
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return e.errno;
    }
  }
  const __WASI_FILETYPE_CHARACTER_DEVICE = 2;
  const __WASI_FILETYPE_DIRECTORY = 3;
  const __WASI_FILETYPE_REGULAR_FILE = 4;
  const __WASI_FILETYPE_SYMBOLIC_LINK = 7;
  function _fd_fdstat_get(fd, pbuf) {
    if (ENVIRONMENT_IS_PTHREAD) return proxyToMainThread(18, 0, 1, fd, pbuf);
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      var type = stream.tty
        ? __WASI_FILETYPE_CHARACTER_DEVICE
        : FS.isDir(stream.mode)
        ? __WASI_FILETYPE_DIRECTORY
        : FS.isLink(stream.mode)
        ? __WASI_FILETYPE_SYMBOLIC_LINK
        : __WASI_FILETYPE_REGULAR_FILE;
      (growMemViews(), HEAP8)[pbuf] = type;
      (growMemViews(), HEAP16)[(pbuf + 2) >> 1] = 0;
      (growMemViews(), HEAP64)[(pbuf + 8) >> 3] = BigInt(0);
      (growMemViews(), HEAP64)[(pbuf + 16) >> 3] = BigInt(0);
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return e.errno;
    }
  }
  var doReadv = (stream, iov, iovcnt, offset) => {
    var ret = 0;
    for (var i = 0; i < iovcnt; i++) {
      var ptr = (growMemViews(), HEAPU32)[iov >> 2];
      var len = (growMemViews(), HEAPU32)[(iov + 4) >> 2];
      iov += 8;
      try {
        var curr = FS.read(stream, (growMemViews(), HEAP8), ptr, len, offset);
      } catch (e) {
        if (
          ret > 0
          && e instanceof FS.ErrnoError
          && (e.errno == 6 || e.errno == 6)
        ) {
          break;
        }
        throw e;
      }
      if (curr < 0) return -1;
      ret += curr;
      if (curr < len) break;
      if (typeof offset !== "undefined") offset += curr;
    }
    return ret;
  };
  function _fd_read(fd, iov, iovcnt, pnum) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(19, 0, 1, fd, iov, iovcnt, pnum);
    }
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      var num = doReadv(stream, iov, iovcnt);
      (growMemViews(), HEAPU32)[pnum >> 2] = num;
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return e.errno;
    }
  }
  function _fd_seek(fd, offset, whence, newOffset) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(20, 0, 1, fd, offset, whence, newOffset);
    }
    offset = bigintToI53Checked(offset);
    try {
      if (isNaN(offset)) return EFBIG;
      var stream = SYSCALLS.getStreamFromFD(fd);
      FS.llseek(stream, offset, whence);
      (growMemViews(), HEAP64)[newOffset >> 3] = BigInt(stream.position);
      if (stream.getdents && !offset && whence === SEEK_SET) {
        stream.getdents = null;
      }
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return e.errno;
    }
  }
  var doWritev = (stream, iov, iovcnt, offset) => {
    if (iovcnt == 1) {
      return FS.write(
        stream,
        (growMemViews(), HEAP8),
        (growMemViews(), HEAPU32)[iov >> 2],
        (growMemViews(), HEAPU32)[(iov + 4) >> 2],
        offset,
      );
    }
    var total = 0;
    for (var i = 0, p = iov; i < iovcnt; i++, p += 8) {
      total += (growMemViews(), HEAPU32)[(p + 4) >> 2];
    }
    var view = new Uint8Array(total);
    var voff = 0;
    for (i = 0; i < iovcnt; i++, iov += 8) {
      var ptr = (growMemViews(), HEAPU32)[iov >> 2];
      var len = (growMemViews(), HEAPU32)[(iov + 4) >> 2];
      view.set((growMemViews(), HEAPU8).subarray(ptr, ptr + len), voff);
      voff += len;
    }
    return FS.write(stream, view, 0, total, offset);
  };
  function _fd_write(fd, iov, iovcnt, pnum) {
    if (ENVIRONMENT_IS_PTHREAD) {
      return proxyToMainThread(21, 0, 1, fd, iov, iovcnt, pnum);
    }
    try {
      var stream = SYSCALLS.getStreamFromFD(fd);
      var num = doWritev(stream, iov, iovcnt);
      (growMemViews(), HEAPU32)[pnum >> 2] = num;
      return 0;
    } catch (e) {
      if (typeof FS === "undefined" || !(e.name === "ErrnoError")) throw e;
      return e.errno;
    }
  }
  var _exit = (status, implicit) => {
    EXITSTATUS = status;
    checkUnflushedContent();
    if (ENVIRONMENT_IS_PTHREAD) {
      assert(!implicit);
      exitOnMainThread(status);
      throw "unwind";
    }
    if (keepRuntimeAlive() && !implicit) {
      var msg =
        `program exited (with status: ${status}), but keepRuntimeAlive() is set (counter=${runtimeKeepaliveCounter}) due to an async operation, so halting execution but not exiting the runtime or preventing further async execution (you can use emscripten_force_exit, if you want to force a true shutdown)`;
      err(msg);
    }
    _proc_exit(status);
  };
  var syscallGetVarargP = syscallGetVarargI;
  PThread.init();
  FS.createPreloadedFile = (
    parent,
    name,
    url,
    canRead,
    canWrite,
    onload,
    onerror,
    dontCreateFile,
    canOwn,
    preFinish,
  ) => {
    FS_preloadFile(
      parent,
      name,
      url,
      canRead,
      canWrite,
      dontCreateFile,
      canOwn,
      preFinish,
    )
      .then(onload)
      .catch(onerror);
  };
  FS.preloadFile = FS_preloadFile;
  if (!ENVIRONMENT_IS_PTHREAD) FS.staticInit();
  (() => {
    let proto = ClassHandle.prototype;
    Object.assign(proto, {
      isAliasOf(other) {
        if (!(this instanceof ClassHandle)) return false;
        if (!(other instanceof ClassHandle)) return false;
        var leftClass = this.$$.ptrType.registeredClass;
        var left = this.$$.ptr;
        other.$$ = other.$$;
        var rightClass = other.$$.ptrType.registeredClass;
        var right = other.$$.ptr;
        while (leftClass.baseClass) {
          left = leftClass.upcast(left);
          leftClass = leftClass.baseClass;
        }
        while (rightClass.baseClass) {
          right = rightClass.upcast(right);
          rightClass = rightClass.baseClass;
        }
        return leftClass === rightClass && left === right;
      },
      clone() {
        if (!this.$$.ptr) throwInstanceAlreadyDeleted(this);
        if (this.$$.preservePointerOnDelete) {
          this.$$.count.value += 1;
          return this;
        } else {
          var clone = attachFinalizer(
            Object.create(Object.getPrototypeOf(this), {
              $$: { value: shallowCopyInternalPointer(this.$$) },
            }),
          );
          clone.$$.count.value += 1;
          clone.$$.deleteScheduled = false;
          return clone;
        }
      },
      delete() {
        if (!this.$$.ptr) throwInstanceAlreadyDeleted(this);
        if (this.$$.deleteScheduled && !this.$$.preservePointerOnDelete) {
          throwBindingError("Object already scheduled for deletion");
        }
        detachFinalizer(this);
        releaseClassHandle(this.$$);
        if (!this.$$.preservePointerOnDelete) {
          this.$$.smartPtr = void 0;
          this.$$.ptr = void 0;
        }
      },
      isDeleted() {
        return !this.$$.ptr;
      },
      deleteLater() {
        if (!this.$$.ptr) throwInstanceAlreadyDeleted(this);
        if (this.$$.deleteScheduled && !this.$$.preservePointerOnDelete) {
          throwBindingError("Object already scheduled for deletion");
        }
        deletionQueue.push(this);
        if (deletionQueue.length === 1 && void 0) (void 0)(flushPendingDeletes);
        this.$$.deleteScheduled = true;
        return this;
      },
    });
    const symbolDispose = Symbol.dispose;
    if (symbolDispose) proto[symbolDispose] = proto["delete"];
  })();
  (() => {
    Object.assign(RegisteredPointer.prototype, {
      getPointee(ptr) {
        if (this.rawGetPointee) ptr = this.rawGetPointee(ptr);
        return ptr;
      },
      destructor(ptr) {
        this.rawDestructor?.(ptr);
      },
      readValueFromPointer: readPointer,
      fromWireType: RegisteredPointer_fromWireType,
    });
  })();
  assert(emval_handles.length === 10);
  (function() {
    if (ENVIRONMENT_IS_PTHREAD) return;
    assert(
      true,
      "INITIAL_MEMORY should be larger than STACK_SIZE, was 33554432! (STACK_SIZE=2097152)",
    );
    wasmMemory = new WebAssembly.Memory({
      initial: 512,
      maximum: 4096,
      shared: true,
    });
    updateMemoryViews();
  })();
  if (Module["noExitRuntime"]) noExitRuntime = Module["noExitRuntime"];
  if (Module["print"]) out = Module["print"];
  if (Module["printErr"]) err = Module["printErr"];
  (function() {
    ignoredModuleProp("fetchSettings");
    ignoredModuleProp("logReadFiles");
    ignoredModuleProp("loadSplitModule");
    ignoredModuleProp("onMalloc");
    ignoredModuleProp("onRealloc");
    ignoredModuleProp("onFree");
    ignoredModuleProp("onSbrkGrow");
    ignoredModuleProp("onCOSCacheHit");
    ignoredModuleProp("onCOSCacheMiss");
    ignoredModuleProp("onCOSStore");
    ignoredModuleProp("GL_MAX_TEXTURE_IMAGE_UNITS");
    ignoredModuleProp("SDL_canPlayWithWebAudio");
    ignoredModuleProp("SDL_numSimultaneouslyQueuedBuffers");
    ignoredModuleProp("freePreloadedMediaOnUse");
    ignoredModuleProp("preinitializedWebGLContext");
    ignoredModuleProp("keyboardListeningElement");
    ignoredModuleProp("doNotCaptureKeyboard");
    ignoredModuleProp("extraStackTrace");
    ignoredModuleProp("preloadPlugins");
    ignoredModuleProp("preMainLoop");
    ignoredModuleProp("postMainLoop");
    ignoredModuleProp("forcedAspectRatio");
    ignoredModuleProp("mainScriptUrlOrBlob");
    ignoredModuleProp("onFullScreen");
    ignoredModuleProp("INITIAL_MEMORY");
    ignoredModuleProp("wasmMemory");
    ignoredModuleProp("wasmBinary");
  })();
  if (Module["arguments"]) Module["arguments"];
  if (Module["thisProgram"]) thisProgram = Module["thisProgram"];
  assert(
    typeof Module["memoryInitializerPrefixURL"] === "undefined",
    "Module.memoryInitializerPrefixURL option was removed, use Module.locateFile instead",
  );
  assert(
    typeof Module["pthreadMainPrefixURL"] === "undefined",
    "Module.pthreadMainPrefixURL option was removed, use Module.locateFile instead",
  );
  assert(
    typeof Module["cdInitializerPrefixURL"] === "undefined",
    "Module.cdInitializerPrefixURL option was removed, use Module.locateFile instead",
  );
  assert(
    typeof Module["filePackagePrefixURL"] === "undefined",
    "Module.filePackagePrefixURL option was removed, use Module.locateFile instead",
  );
  assert(
    typeof Module["read"] === "undefined",
    "Module.read option was removed",
  );
  assert(
    typeof Module["readAsync"] === "undefined",
    "Module.readAsync option was removed (modify readAsync in JS)",
  );
  assert(
    typeof Module["readBinary"] === "undefined",
    "Module.readBinary option was removed (modify readBinary in JS)",
  );
  assert(
    typeof Module["setWindowTitle"] === "undefined",
    "Module.setWindowTitle option was removed (modify emscripten_set_window_title in JS)",
  );
  assert(
    typeof Module["TOTAL_MEMORY"] === "undefined",
    "Module.TOTAL_MEMORY has been renamed Module.INITIAL_MEMORY",
  );
  assert(
    typeof Module["ENVIRONMENT"] === "undefined",
    "Module.ENVIRONMENT has been deprecated. To force the environment, use the ENVIRONMENT compile-time option (for example, -sENVIRONMENT=web or -sENVIRONMENT=node)",
  );
  assert(
    typeof Module["STACK_SIZE"] === "undefined",
    "STACK_SIZE can no longer be set at runtime.  Use -sSTACK_SIZE at link time",
  );
  var preInit = Module["preInit"];
  if (preInit) {
    if (typeof preInit === "function") Module["preInit"] = preInit = [preInit];
    while (preInit.length > 0) preInit.shift()();
  }
  consumedModuleProp("preInit");
  Module["FS"] = FS;
  [
    "writeI53ToI64",
    "writeI53ToI64Clamped",
    "writeI53ToI64Signaling",
    "writeI53ToU64Clamped",
    "writeI53ToU64Signaling",
    "readI53FromI64",
    "readI53FromU64",
    "convertI32PairToI53",
    "convertI32PairToI53Checked",
    "convertU32PairToI53",
    "getTempRet0",
    "setTempRet0",
    "inetPton4",
    "inetNtop4",
    "inetPton6",
    "inetNtop6",
    "readSockaddr",
    "writeSockaddr",
    "runMainThreadEmAsm",
    "jstoi_q",
    "autoResumeAudioContext",
    "getDynCaller",
    "dynCall",
    "runtimeKeepalivePop",
    "asmjsMangle",
    "HandleAllocator",
    "addOnInit",
    "addOnPostCtor",
    "addOnPreMain",
    "addOnExit",
    "STACK_SIZE",
    "POINTER_SIZE",
    "ASSERTIONS",
    "ccall",
    "cwrap",
    "convertJsFunctionToWasm",
    "getEmptyTableSlot",
    "updateTableMap",
    "getFunctionAddress",
    "addFunction",
    "removeFunction",
    "setValue",
    "getValue",
    "intArrayToString",
    "stringToAscii",
    "stringToNewUTF8",
    "stringToUTF8OnStack",
    "writeArrayToMemory",
    "registerKeyEventCallback",
    "maybeCStringToJsString",
    "findEventTarget",
    "getBoundingClientRect",
    "fillMouseEventData",
    "registerMouseEventCallback",
    "registerWheelEventCallback",
    "registerUiEventCallback",
    "registerFocusEventCallback",
    "fillDeviceOrientationEventData",
    "registerDeviceOrientationEventCallback",
    "fillDeviceMotionEventData",
    "registerDeviceMotionEventCallback",
    "screenOrientation",
    "fillOrientationChangeEventData",
    "registerOrientationChangeEventCallback",
    "fillFullscreenChangeEventData",
    "registerFullscreenChangeEventCallback",
    "callCanvasResizedCallback",
    "JSEvents_requestFullscreen",
    "JSEvents_resizeCanvasForFullscreen",
    "registerRestoreOldStyle",
    "hideEverythingExceptGivenElement",
    "restoreHiddenElements",
    "setLetterbox",
    "currentFullscreenStrategy",
    "softFullscreenResizeWebGLRenderTarget",
    "doRequestFullscreen",
    "fillPointerlockChangeEventData",
    "registerPointerlockChangeEventCallback",
    "registerPointerlockErrorEventCallback",
    "requestPointerLock",
    "fillVisibilityChangeEventData",
    "registerVisibilityChangeEventCallback",
    "registerTouchEventCallback",
    "fillGamepadEventData",
    "registerGamepadEventCallback",
    "registerBeforeUnloadEventCallback",
    "fillBatteryEventData",
    "registerBatteryEventCallback",
    "setCanvasElementSizeCallingThread",
    "setCanvasElementSizeMainThread",
    "setCanvasElementSize",
    "getCanvasSizeCallingThread",
    "getCanvasSizeMainThread",
    "getCanvasElementSize",
    "jsStackTrace",
    "getCallstack",
    "convertPCtoSourceLocation",
    "wasiRightsToMuslOFlags",
    "wasiOFlagsToMuslOFlags",
    "safeSetTimeout",
    "safeClearTimeout",
    "setImmediateWrapped",
    "safeRequestAnimationFrame",
    "clearImmediateWrapped",
    "registerPostMainLoop",
    "registerPreMainLoop",
    "getPromise",
    "makePromise",
    "addPromise",
    "idsToPromises",
    "makePromiseCallback",
    "findMatchingCatch",
    "incrementUncaughtExceptionCount",
    "decrementUncaughtExceptionCount",
    "Browser_asyncPrepareDataCounter",
    "arraySum",
    "addDays",
    "getSocketFromFD",
    "getSocketAddress",
    "FS_mkdirTree",
    "_setNetworkCallback",
    "heapObjectForWebGLType",
    "toTypedArrayIndex",
    "webgl_enable_ANGLE_instanced_arrays",
    "webgl_enable_OES_vertex_array_object",
    "webgl_enable_WEBGL_draw_buffers",
    "webgl_enable_WEBGL_multi_draw",
    "webgl_enable_EXT_polygon_offset_clamp",
    "webgl_enable_EXT_clip_control",
    "webgl_enable_WEBGL_polygon_mode",
    "emscriptenWebGLGet",
    "computeUnpackAlignedImageSize",
    "colorChannelsInGlTextureFormat",
    "emscriptenWebGLGetTexPixelData",
    "emscriptenWebGLGetUniform",
    "webglGetProgramUniformLocation",
    "webglGetUniformLocation",
    "webglPrepareUniformLocationsBeforeFirstUse",
    "webglGetLeftBracePos",
    "emscriptenWebGLGetVertexAttrib",
    "__glGetActiveAttribOrUniform",
    "writeGLArray",
    "registerWebGlEventCallback",
    "runAndAbortIfError",
    "emscriptenWebGLGetIndexed",
    "webgl_enable_WEBGL_draw_instanced_base_vertex_base_instance",
    "webgl_enable_WEBGL_multi_draw_instanced_base_vertex_base_instance",
    "writeStringToMemory",
    "writeAsciiToMemory",
    "allocateUTF8",
    "allocateUTF8OnStack",
    "demangle",
    "stackTrace",
    "getNativeTypeSize",
    "getInheritedInstanceCount",
    "getLiveInheritedInstances",
    "proxyToMainThreadPromise",
    "getFunctionArgsName",
    "getEnumValueType",
    "PureVirtualError",
    "createJsInvoker",
    "registerInheritedInstance",
    "unregisterInheritedInstance",
    "enumReadValueFromPointer",
    "installIndexedIterator",
    "setDelayFunction",
    "validateThis",
    "count_emval_handles",
  ].forEach(function(sym) {
    unexportedRuntimeSymbol(sym);
  });
  [
    "run",
    "out",
    "err",
    "callMain",
    "abort",
    "wasmExports",
    "writeStackCookie",
    "checkStackCookie",
    "INT53_MAX",
    "INT53_MIN",
    "bigintToI53Checked",
    "HEAP8",
    "HEAP16",
    "HEAPU16",
    "HEAP32",
    "HEAPU32",
    "HEAPF32",
    "HEAPF64",
    "HEAP64",
    "HEAPU64",
    "stackSave",
    "stackRestore",
    "stackAlloc",
    "createNamedFunction",
    "ptrToString",
    "zeroMemory",
    "exitJS",
    "getHeapMax",
    "growMemory",
    "ENV",
    "withStackSave",
    "ERRNO_CODES",
    "strError",
    "DNS",
    "Protocols",
    "timers",
    "warnOnce",
    "readEmAsmArgsArray",
    "readEmAsmArgs",
    "runEmAsmFunction",
    "getExecutableName",
    "getWasmTableEntry",
    "handleException",
    "keepRuntimeAlive",
    "runtimeKeepalivePush",
    "callUserCallback",
    "maybeExit",
    "asyncLoad",
    "alignMemory",
    "mmapAlloc",
    "wasmTable",
    "wasmMemory",
    "getUniqueRunDependency",
    "noExitRuntime",
    "addRunDependency",
    "removeRunDependency",
    "addOnPreRun",
    "addOnPostRun",
    "STACK_ALIGN",
    "freeTableIndexes",
    "functionsInTableMap",
    "PATH",
    "PATH_FS",
    "UTF8Decoder",
    "UTF8ArrayToString",
    "UTF8ToString",
    "stringToUTF8Array",
    "stringToUTF8",
    "lengthBytesUTF8",
    "intArrayFromString",
    "AsciiToString",
    "UTF16Decoder",
    "UTF16ToString",
    "stringToUTF16",
    "lengthBytesUTF16",
    "UTF32ToString",
    "stringToUTF32",
    "lengthBytesUTF32",
    "JSEvents",
    "specialHTMLTargets",
    "findCanvasEventTarget",
    "restoreOldWindowedStyle",
    "UNWIND_CACHE",
    "ExitStatus",
    "getEnvStrings",
    "checkWasiClock",
    "doReadv",
    "doWritev",
    "initRandomFill",
    "randomFill",
    "emSetImmediate",
    "emClearImmediate",
    "promiseMap",
    "uncaughtExceptionCount",
    "exceptionCaught",
    "ExceptionInfo",
    "Browser",
    "requestFullscreen",
    "setCanvasSize",
    "createContext",
    "wget",
    "MONTH_DAYS_REGULAR",
    "MONTH_DAYS_LEAP",
    "MONTH_DAYS_REGULAR_CUMULATIVE",
    "MONTH_DAYS_LEAP_CUMULATIVE",
    "isLeapYear",
    "ydayFromDate",
    "SYSCALLS",
    "preloadPlugins",
    "FS_createPreloadedFile",
    "FS_preloadFile",
    "FS_modeStringToFlags",
    "FS_getMode",
    "FS_fileDataToTypedArray",
    "FS_stdin_getChar_buffer",
    "FS_stdin_getChar",
    "FS_unlink",
    "FS_createPath",
    "FS_createDevice",
    "FS_readFile",
    "FS_lookupPath",
    "FS_getPath",
    "FS_hashName",
    "FS_hashAddNode",
    "FS_hashRemoveNode",
    "FS_lookupNode",
    "FS_createNode",
    "FS_destroyNode",
    "FS_isRoot",
    "FS_isMountpoint",
    "FS_isFile",
    "FS_isDir",
    "FS_isLink",
    "FS_isChrdev",
    "FS_isBlkdev",
    "FS_isFIFO",
    "FS_isSocket",
    "FS_flagsToPermissionString",
    "FS_nodePermissions",
    "FS_mayLookup",
    "FS_mayCreate",
    "FS_mayDelete",
    "FS_mayOpen",
    "FS_checkOpExists",
    "FS_nextfd",
    "FS_getStreamChecked",
    "FS_getStream",
    "FS_createStream",
    "FS_closeStream",
    "FS_dupStream",
    "FS_doSetAttr",
    "FS_major",
    "FS_minor",
    "FS_makedev",
    "FS_registerDevice",
    "FS_getDevice",
    "FS_getMounts",
    "FS_syncfs",
    "FS_mount",
    "FS_unmount",
    "FS_lookup",
    "FS_mknod",
    "FS_statfs",
    "FS_statfsStream",
    "FS_statfsNode",
    "FS_create",
    "FS_mkdir",
    "FS_mkdev",
    "FS_symlink",
    "FS_link",
    "FS_rename",
    "FS_rmdir",
    "FS_readdir",
    "FS_readlink",
    "FS_stat",
    "FS_fstat",
    "FS_lstat",
    "FS_doChmod",
    "FS_chmod",
    "FS_lchmod",
    "FS_fchmod",
    "FS_doChown",
    "FS_chown",
    "FS_lchown",
    "FS_fchown",
    "FS_doTruncate",
    "FS_truncate",
    "FS_ftruncate",
    "FS_utime",
    "FS_open",
    "FS_close",
    "FS_isClosed",
    "FS_llseek",
    "FS_read",
    "FS_write",
    "FS_mmap",
    "FS_msync",
    "FS_ioctl",
    "FS_writeFile",
    "FS_cwd",
    "FS_chdir",
    "FS_createDefaultDirectories",
    "FS_createDefaultDevices",
    "FS_createSpecialDirectories",
    "FS_createStandardStreams",
    "FS_staticInit",
    "FS_init",
    "FS_quit",
    "FS_analyzePath",
    "FS_createFile",
    "FS_createDataFile",
    "FS_forceLoadFile",
    "FS_createLazyFile",
    "MEMFS",
    "TTY",
    "PIPEFS",
    "SOCKFS",
    "tempFixedLengthArray",
    "miniTempWebGLFloatBuffers",
    "miniTempWebGLIntBuffers",
    "GL",
    "AL",
    "GLUT",
    "EGL",
    "GLEW",
    "IDBStore",
    "SDL",
    "SDL_gfx",
    "waitAsyncPolyfilled",
    "print",
    "printErr",
    "jstoi_s",
    "PThread",
    "terminateWorker",
    "cleanupThread",
    "registerTLSInit",
    "spawnThread",
    "exitOnMainThread",
    "proxyToMainThread",
    "proxiedJSCallArgs",
    "invokeEntryPoint",
    "checkMailbox",
    "InternalError",
    "BindingError",
    "throwInternalError",
    "throwBindingError",
    "registeredTypes",
    "awaitingDependencies",
    "typeDependencies",
    "tupleRegistrations",
    "structRegistrations",
    "sharedRegisterType",
    "whenDependentTypesAreResolved",
    "getTypeName",
    "getFunctionName",
    "heap32VectorToArray",
    "requireRegisteredType",
    "usesDestructorStack",
    "argsUseStackAlloc",
    "checkArgCount",
    "getRequiredArgCount",
    "UnboundTypeError",
    "invokerFunctions",
    "EmValType",
    "EmValOptionalType",
    "throwUnboundTypeError",
    "ensureOverloadTable",
    "exposePublicSymbol",
    "replacePublicSymbol",
    "embindRepr",
    "registeredInstances",
    "getBasestPointer",
    "getInheritedInstance",
    "registeredPointers",
    "registerType",
    "integerReadValueFromPointer",
    "floatReadValueFromPointer",
    "assertIntegerRange",
    "readPointer",
    "runDestructors",
    "craftInvokerFunction",
    "embind__requireFunction",
    "genericPointerToWireType",
    "constNoSmartPtrRawPointerToWireType",
    "nonConstNoSmartPtrRawPointerToWireType",
    "init_RegisteredPointer",
    "RegisteredPointer",
    "RegisteredPointer_fromWireType",
    "runDestructor",
    "releaseClassHandle",
    "finalizationRegistry",
    "detachFinalizer",
    "attachFinalizer",
    "makeClassHandle",
    "init_ClassHandle",
    "ClassHandle",
    "throwInstanceAlreadyDeleted",
    "deletionQueue",
    "flushPendingDeletes",
    "delayFunction",
    "RegisteredClass",
    "shallowCopyInternalPointer",
    "downcastPointer",
    "upcastPointer",
    "makeLegalFunctionName",
    "emval_freelist",
    "emval_handles",
    "emval_symbols",
    "getStringOrSymbol",
    "Emval",
    "emval_returnValue",
    "emval_lookupTypes",
    "emval_methodCallers",
    "emval_addMethodCaller",
    "emval_invokerFunctions",
  ].forEach(unexportedRuntimeSymbol);
  var proxiedFunctionTable = [
    exitOnMainThread,
    _proc_exit,
    ___syscall_dup,
    ___syscall_dup3,
    ___syscall_fcntl64,
    ___syscall_fstat64,
    ___syscall_ioctl,
    ___syscall_lstat64,
    ___syscall_newfstatat,
    ___syscall_openat,
    ___syscall_renameat,
    ___syscall_stat64,
    ___syscall_unlinkat,
    __mmap_js,
    __munmap_js,
    _environ_get,
    _environ_sizes_get,
    _fd_close,
    _fd_fdstat_get,
    _fd_read,
    _fd_seek,
    _fd_write,
  ];
  var ASM_CONSTS = {
    2004318: () => Module.getRandomValue(),
    2004354: () => {
      if (Module.getRandomValue === void 0) {
        try {
          var window_ = "object" === typeof window ? window : self;
          var crypto_ = typeof window_.crypto !== "undefined"
            ? window_.crypto
            : window_.msCrypto;
          var randomValuesStandard = function() {
            var buf = new Uint32Array(1);
            crypto_.getRandomValues(buf);
            return buf[0] >>> 0;
          };
          randomValuesStandard();
          Module.getRandomValue = randomValuesStandard;
        } catch (e) {
          try {
            var crypto = require("crypto");
            var randomValueNodeJS = function() {
              var buf = crypto["randomBytes"](4);
              return (
                ((buf[0] << 24) | (buf[1] << 16) | (buf[2] << 8) | buf[3]) >>> 0
              );
            };
            randomValueNodeJS();
            Module.getRandomValue = randomValueNodeJS;
          } catch (e) {
            throw "No secure random number generator found";
          }
        }
      }
    },
  };
  function js_console_log(level, message) {
    const msg = UTF8ToString(message);
    switch (level) {
      case 0:
      case 1:
      case 2:
        console.log(msg);
        break;
      case 3:
        console.warn(msg);
        break;
      case 4:
      case 5:
        console.error(msg);
        break;
      default:
        console.log(msg);
    }
  }
  var ___getTypeName = makeInvalidEarlyAccess("___getTypeName");
  var __embind_initialize_bindings = makeInvalidEarlyAccess(
    "__embind_initialize_bindings",
  );
  var _strerror = makeInvalidEarlyAccess("_strerror");
  var _malloc = makeInvalidEarlyAccess("_malloc");
  var _free = makeInvalidEarlyAccess("_free");
  var _fflush = makeInvalidEarlyAccess("_fflush");
  makeInvalidEarlyAccess("_htons");
  makeInvalidEarlyAccess("_ntohs");
  var _pthread_self = makeInvalidEarlyAccess("_pthread_self");
  makeInvalidEarlyAccess("__emscripten_tls_init");
  var _emscripten_builtin_memalign = makeInvalidEarlyAccess(
    "_emscripten_builtin_memalign",
  );
  var __emscripten_thread_init = makeInvalidEarlyAccess(
    "__emscripten_thread_init",
  );
  var ___set_thread_state = makeInvalidEarlyAccess("___set_thread_state");
  var __emscripten_thread_crashed = makeInvalidEarlyAccess(
    "__emscripten_thread_crashed",
  );
  var _emscripten_stack_get_end = makeInvalidEarlyAccess(
    "_emscripten_stack_get_end",
  );
  makeInvalidEarlyAccess("_emscripten_stack_get_base");
  var __emscripten_run_js_on_main_thread_done = makeInvalidEarlyAccess(
    "__emscripten_run_js_on_main_thread_done",
  );
  var __emscripten_run_js_on_main_thread = makeInvalidEarlyAccess(
    "__emscripten_run_js_on_main_thread",
  );
  var __emscripten_thread_free_data = makeInvalidEarlyAccess(
    "__emscripten_thread_free_data",
  );
  var __emscripten_thread_exit = makeInvalidEarlyAccess(
    "__emscripten_thread_exit",
  );
  var __emscripten_check_mailbox = makeInvalidEarlyAccess(
    "__emscripten_check_mailbox",
  );
  var _setThrew = makeInvalidEarlyAccess("_setThrew");
  var _emscripten_stack_init = makeInvalidEarlyAccess("_emscripten_stack_init");
  var _emscripten_stack_set_limits = makeInvalidEarlyAccess(
    "_emscripten_stack_set_limits",
  );
  makeInvalidEarlyAccess("_emscripten_stack_get_free");
  var __emscripten_stack_restore = makeInvalidEarlyAccess(
    "__emscripten_stack_restore",
  );
  var __emscripten_stack_alloc = makeInvalidEarlyAccess(
    "__emscripten_stack_alloc",
  );
  var _emscripten_stack_get_current = makeInvalidEarlyAccess(
    "_emscripten_stack_get_current",
  );
  makeInvalidEarlyAccess("__indirect_function_table");
  var wasmTable = makeInvalidEarlyAccess("wasmTable");
  function assignWasmExports(wasmExports) {
    assert(
      typeof wasmExports["__getTypeName"] !== "undefined",
      "missing Wasm export: __getTypeName",
    );
    assert(
      typeof wasmExports["_embind_initialize_bindings"] !== "undefined",
      "missing Wasm export: _embind_initialize_bindings",
    );
    assert(
      typeof wasmExports["strerror"] !== "undefined",
      "missing Wasm export: strerror",
    );
    assert(
      typeof wasmExports["malloc"] !== "undefined",
      "missing Wasm export: malloc",
    );
    assert(
      typeof wasmExports["free"] !== "undefined",
      "missing Wasm export: free",
    );
    assert(
      typeof wasmExports["fflush"] !== "undefined",
      "missing Wasm export: fflush",
    );
    assert(
      typeof wasmExports["htons"] !== "undefined",
      "missing Wasm export: htons",
    );
    assert(
      typeof wasmExports["ntohs"] !== "undefined",
      "missing Wasm export: ntohs",
    );
    assert(
      typeof wasmExports["pthread_self"] !== "undefined",
      "missing Wasm export: pthread_self",
    );
    assert(
      typeof wasmExports["_emscripten_tls_init"] !== "undefined",
      "missing Wasm export: _emscripten_tls_init",
    );
    assert(
      typeof wasmExports["emscripten_builtin_memalign"] !== "undefined",
      "missing Wasm export: emscripten_builtin_memalign",
    );
    assert(
      typeof wasmExports["_emscripten_thread_init"] !== "undefined",
      "missing Wasm export: _emscripten_thread_init",
    );
    assert(
      typeof wasmExports["__set_thread_state"] !== "undefined",
      "missing Wasm export: __set_thread_state",
    );
    assert(
      typeof wasmExports["_emscripten_thread_crashed"] !== "undefined",
      "missing Wasm export: _emscripten_thread_crashed",
    );
    assert(
      typeof wasmExports["emscripten_stack_get_end"] !== "undefined",
      "missing Wasm export: emscripten_stack_get_end",
    );
    assert(
      typeof wasmExports["emscripten_stack_get_base"] !== "undefined",
      "missing Wasm export: emscripten_stack_get_base",
    );
    assert(
      typeof wasmExports["_emscripten_run_js_on_main_thread_done"]
        !== "undefined",
      "missing Wasm export: _emscripten_run_js_on_main_thread_done",
    );
    assert(
      typeof wasmExports["_emscripten_run_js_on_main_thread"] !== "undefined",
      "missing Wasm export: _emscripten_run_js_on_main_thread",
    );
    assert(
      typeof wasmExports["_emscripten_thread_free_data"] !== "undefined",
      "missing Wasm export: _emscripten_thread_free_data",
    );
    assert(
      typeof wasmExports["_emscripten_thread_exit"] !== "undefined",
      "missing Wasm export: _emscripten_thread_exit",
    );
    assert(
      typeof wasmExports["_emscripten_check_mailbox"] !== "undefined",
      "missing Wasm export: _emscripten_check_mailbox",
    );
    assert(
      typeof wasmExports["setThrew"] !== "undefined",
      "missing Wasm export: setThrew",
    );
    assert(
      typeof wasmExports["emscripten_stack_init"] !== "undefined",
      "missing Wasm export: emscripten_stack_init",
    );
    assert(
      typeof wasmExports["emscripten_stack_set_limits"] !== "undefined",
      "missing Wasm export: emscripten_stack_set_limits",
    );
    assert(
      typeof wasmExports["emscripten_stack_get_free"] !== "undefined",
      "missing Wasm export: emscripten_stack_get_free",
    );
    assert(
      typeof wasmExports["_emscripten_stack_restore"] !== "undefined",
      "missing Wasm export: _emscripten_stack_restore",
    );
    assert(
      typeof wasmExports["_emscripten_stack_alloc"] !== "undefined",
      "missing Wasm export: _emscripten_stack_alloc",
    );
    assert(
      typeof wasmExports["emscripten_stack_get_current"] !== "undefined",
      "missing Wasm export: emscripten_stack_get_current",
    );
    assert(
      typeof wasmExports["__indirect_function_table"] !== "undefined",
      "missing Wasm export: __indirect_function_table",
    );
    ___getTypeName = createExportWrapper(
      "__getTypeName",
      wasmExports["__getTypeName"],
      1,
    );
    __embind_initialize_bindings = createExportWrapper(
      "_embind_initialize_bindings",
      wasmExports["_embind_initialize_bindings"],
      0,
    );
    _strerror = createExportWrapper("strerror", wasmExports["strerror"], 1);
    _malloc = createExportWrapper("malloc", wasmExports["malloc"], 1);
    _free = createExportWrapper("free", wasmExports["free"], 1);
    _fflush = createExportWrapper("fflush", wasmExports["fflush"], 1);
    createExportWrapper("htons", wasmExports["htons"], 1);
    createExportWrapper("ntohs", wasmExports["ntohs"], 1);
    _pthread_self = wasmExports["pthread_self"];
    createExportWrapper(
      "_emscripten_tls_init",
      wasmExports["_emscripten_tls_init"],
      0,
    );
    _emscripten_builtin_memalign = createExportWrapper(
      "emscripten_builtin_memalign",
      wasmExports["emscripten_builtin_memalign"],
      2,
    );
    __emscripten_thread_init = createExportWrapper(
      "_emscripten_thread_init",
      wasmExports["_emscripten_thread_init"],
      6,
    );
    ___set_thread_state = createExportWrapper(
      "__set_thread_state",
      wasmExports["__set_thread_state"],
      4,
    );
    __emscripten_thread_crashed = createExportWrapper(
      "_emscripten_thread_crashed",
      wasmExports["_emscripten_thread_crashed"],
      0,
    );
    _emscripten_stack_get_end = wasmExports["emscripten_stack_get_end"];
    wasmExports["emscripten_stack_get_base"];
    __emscripten_run_js_on_main_thread_done = createExportWrapper(
      "_emscripten_run_js_on_main_thread_done",
      wasmExports["_emscripten_run_js_on_main_thread_done"],
      4,
    );
    __emscripten_run_js_on_main_thread = createExportWrapper(
      "_emscripten_run_js_on_main_thread",
      wasmExports["_emscripten_run_js_on_main_thread"],
      5,
    );
    __emscripten_thread_free_data = createExportWrapper(
      "_emscripten_thread_free_data",
      wasmExports["_emscripten_thread_free_data"],
      1,
    );
    __emscripten_thread_exit = createExportWrapper(
      "_emscripten_thread_exit",
      wasmExports["_emscripten_thread_exit"],
      1,
    );
    __emscripten_check_mailbox = createExportWrapper(
      "_emscripten_check_mailbox",
      wasmExports["_emscripten_check_mailbox"],
      0,
    );
    _setThrew = createExportWrapper("setThrew", wasmExports["setThrew"], 2);
    _emscripten_stack_init = wasmExports["emscripten_stack_init"];
    _emscripten_stack_set_limits = wasmExports["emscripten_stack_set_limits"];
    wasmExports["emscripten_stack_get_free"];
    __emscripten_stack_restore = wasmExports["_emscripten_stack_restore"];
    __emscripten_stack_alloc = wasmExports["_emscripten_stack_alloc"];
    _emscripten_stack_get_current = wasmExports["emscripten_stack_get_current"];
    wasmTable = wasmExports["__indirect_function_table"];
  }
  var wasmImports;
  function assignWasmImports() {
    wasmImports = {
      __assert_fail: ___assert_fail,
      __cxa_throw: ___cxa_throw,
      __syscall_dup: ___syscall_dup,
      __syscall_dup3: ___syscall_dup3,
      __syscall_fcntl64: ___syscall_fcntl64,
      __syscall_fstat64: ___syscall_fstat64,
      __syscall_ioctl: ___syscall_ioctl,
      __syscall_lstat64: ___syscall_lstat64,
      __syscall_newfstatat: ___syscall_newfstatat,
      __syscall_openat: ___syscall_openat,
      __syscall_renameat: ___syscall_renameat,
      __syscall_stat64: ___syscall_stat64,
      __syscall_unlinkat: ___syscall_unlinkat,
      _abort_js: __abort_js,
      _embind_register_bigint: __embind_register_bigint,
      _embind_register_bool: __embind_register_bool,
      _embind_register_class: __embind_register_class,
      _embind_register_class_class_function: __embind_register_class_class_function,
      _embind_register_class_constructor: __embind_register_class_constructor,
      _embind_register_class_function: __embind_register_class_function,
      _embind_register_emval: __embind_register_emval,
      _embind_register_float: __embind_register_float,
      _embind_register_integer: __embind_register_integer,
      _embind_register_memory_view: __embind_register_memory_view,
      _embind_register_optional: __embind_register_optional,
      _embind_register_std_string: __embind_register_std_string,
      _embind_register_std_wstring: __embind_register_std_wstring,
      _embind_register_user_type_definition: __embind_register_user_type_definition,
      _embind_register_void: __embind_register_void,
      _emscripten_init_main_thread_js: __emscripten_init_main_thread_js,
      _emscripten_notify_mailbox_postmessage: __emscripten_notify_mailbox_postmessage,
      _emscripten_receive_on_main_thread_js: __emscripten_receive_on_main_thread_js,
      _emscripten_thread_cleanup: __emscripten_thread_cleanup,
      _emscripten_thread_mailbox_await: __emscripten_thread_mailbox_await,
      _emscripten_thread_set_strongref: __emscripten_thread_set_strongref,
      _emscripten_throw_longjmp: __emscripten_throw_longjmp,
      _emval_create_invoker: __emval_create_invoker,
      _emval_decref: __emval_decref,
      _emval_get_global: __emval_get_global,
      _emval_get_property: __emval_get_property,
      _emval_incref: __emval_incref,
      _emval_invoke: __emval_invoke,
      _emval_new_array: __emval_new_array,
      _emval_new_cstring: __emval_new_cstring,
      _emval_new_object: __emval_new_object,
      _emval_run_destructors: __emval_run_destructors,
      _emval_set_property: __emval_set_property,
      _emval_typeof: __emval_typeof,
      _localtime_js: __localtime_js,
      _mmap_js: __mmap_js,
      _munmap_js: __munmap_js,
      _tzset_js: __tzset_js,
      clock_time_get: _clock_time_get,
      emscripten_asm_const_int: _emscripten_asm_const_int,
      emscripten_check_blocking_allowed: _emscripten_check_blocking_allowed,
      emscripten_date_now: _emscripten_date_now,
      emscripten_err: _emscripten_err,
      emscripten_exit_with_live_runtime: _emscripten_exit_with_live_runtime,
      emscripten_get_heap_max: _emscripten_get_heap_max,
      emscripten_get_now: _emscripten_get_now,
      emscripten_num_logical_cores: _emscripten_num_logical_cores,
      emscripten_resize_heap: _emscripten_resize_heap,
      environ_get: _environ_get,
      environ_sizes_get: _environ_sizes_get,
      exit: _exit,
      fd_close: _fd_close,
      fd_fdstat_get: _fd_fdstat_get,
      fd_read: _fd_read,
      fd_seek: _fd_seek,
      fd_write: _fd_write,
      invoke_iii,
      invoke_iiiii,
      invoke_viiii,
      js_console_log,
      memory: wasmMemory,
      proc_exit: _proc_exit,
    };
  }
  function invoke_viiii(index, a1, a2, a3, a4) {
    var sp = stackSave();
    try {
      getWasmTableEntry(index)(a1, a2, a3, a4);
    } catch (e) {
      stackRestore(sp);
      if (!(e instanceof EmscriptenEH)) throw e;
      _setThrew(1, 0);
    }
  }
  function invoke_iii(index, a1, a2) {
    var sp = stackSave();
    try {
      return getWasmTableEntry(index)(a1, a2);
    } catch (e) {
      stackRestore(sp);
      if (!(e instanceof EmscriptenEH)) throw e;
      _setThrew(1, 0);
    }
  }
  function invoke_iiiii(index, a1, a2, a3, a4) {
    var sp = stackSave();
    try {
      return getWasmTableEntry(index)(a1, a2, a3, a4);
    } catch (e) {
      stackRestore(sp);
      if (!(e instanceof EmscriptenEH)) throw e;
      _setThrew(1, 0);
    }
  }
  var startWorker;
  if (ENVIRONMENT_IS_PTHREAD) {
    var initializedJS = false;
    self.onunhandledrejection = (e) => {
      throw e.reason || e;
    };
    self.onmessage = function handleMessage(e) {
      try {
        var msgData = e.data;
        var cmd = msgData.cmd;
        if (cmd == 1) {
          workerID = msgData.workerID;
          let messageQueue = [];
          self.onmessage = (e) => messageQueue.push(e);
          startWorker = () => {
            postMessage({ cmd: 3 });
            for (let msg of messageQueue) handleMessage(msg);
            self.onmessage = handleMessage;
          };
          for (const handler of msgData.handlers) {
            if (!Module[handler] || Module[handler].proxy) {
              Module[handler] = (...args) => {
                postMessage({ cmd: 9, handler, args });
              };
              if (handler == "print") out = Module[handler];
              if (handler == "printErr") err = Module[handler];
            }
          }
          wasmMemory = msgData.wasmMemory;
          updateMemoryViews();
          wasmModule = msgData.wasmModule;
          createWasm();
          run();
          startWorker();
        } else if (cmd == 2) {
          assert(msgData.pthread_ptr);
          assert(wasmMemory, "CMD_RUN received before CMD_LOAD");
          establishStackSpace(msgData.pthread_ptr);
          __emscripten_thread_init(msgData.pthread_ptr, 0, 0, 1, 0, 0);
          PThread.threadInitTLS();
          __emscripten_thread_mailbox_await(msgData.pthread_ptr);
          if (!initializedJS) {
            __embind_initialize_bindings();
            initializedJS = true;
          }
          try {
            invokeEntryPoint(msgData.start_routine, msgData.arg);
          } catch (ex) {
            if (ex != "unwind") throw ex;
          }
        } else if (cmd == 4) {
          if (initializedJS) checkMailbox();
        } else if (cmd) {
          err(`worker: received unknown command ${cmd}`);
          err(msgData);
        }
      } catch (ex) {
        err(`worker: onmessage() captured an uncaught exception: ${ex}`);
        if (ex?.stack) err(ex.stack);
        if (runtimeInitialized) __emscripten_thread_crashed();
        throw ex;
      }
    };
  }
  var calledRun;
  function stackCheckInit() {
    assert(!ENVIRONMENT_IS_PTHREAD);
    _emscripten_stack_init();
    writeStackCookie();
  }
  async function run() {
    assert(!calledRun);
    calledRun = true;
    if (ENVIRONMENT_IS_PTHREAD) {
      initRuntime();
      return;
    }
    stackCheckInit();
    preRun();
    if (runDependencies) await resolveRunDependencies();
    var setStatus = Module["setStatus"];
    if (setStatus) {
      setStatus("Running...");
      await new Promise((resolve) => setTimeout(resolve, 1));
      setTimeout(setStatus, 1, "");
    }
    if (ABORT) return;
    initRuntime();
    Module["onRuntimeInitialized"]?.();
    consumedModuleProp("onRuntimeInitialized");
    assert(
      !Module["_main"],
      "compiled without a main, but one is present. if you added it from JS, use Module[\"onRuntimeInitialized\"]",
    );
    postRun();
  }
  function checkUnflushedContent() {
    var oldOut = out;
    var oldErr = err;
    var has = false;
    out = err = () => {
      has = true;
    };
    try {
      _fflush(0);
      for (var tty of Object.values(TTY.ttys)) {
        if (tty.output.length) has = true;
      }
    } catch (e) {}
    out = oldOut;
    err = oldErr;
    if (has) {
      warnOnce(
        "stdio streams had content in them that was not flushed. you should set EXIT_RUNTIME to 1 (see the Emscripten FAQ), or make sure to emit a newline when you printf etc.",
      );
    }
  }
  var wasmExports;
  if (!ENVIRONMENT_IS_PTHREAD) {
    wasmExports = await createWasm();
    await run();
  }
  for (const prop of Object.keys(Module)) {
    if (!(prop in moduleArg)) {
      Object.defineProperty(moduleArg, prop, {
        configurable: true,
        get() {
          abort(
            `Access to module property ('${prop}') is no longer possible via the module constructor argument; Instead, use the result of the module constructor.`,
          );
        },
      });
    }
  }
  return Module;
}
export default ClientModule;
var isPthread = globalThis.name?.startsWith("em-pthread");
isPthread && ClientModule();
