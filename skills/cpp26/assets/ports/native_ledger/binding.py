"""An owned, synchronous ctypes binding for the documented ledger C ABI."""
import ctypes
import os
from pathlib import Path
import threading


class LedgerError(Exception):
    def __init__(self, status):
        self.status = status
        super().__init__(f"Native ledger status {status}")


def _check(status):
    if status:
        raise LedgerError(status)


class NativeLibrary:
    def __init__(self, path):
        path = Path(os.path.abspath(path))
        # Python 3.8+ Windows DLL search is explicit. Development runtime DLLs
        # are staged alongside this DLL by the example's build.
        self._dll_directory = os.add_dll_directory(str(path.parent)) if os.name == "nt" else None
        self._dll = ctypes.CDLL(str(path))  # cdecl, not WinDLL/stdcall
        signatures = {
            "cppe_ledger_abi_version": ([], ctypes.c_uint32),
            "cppe_ledger_open": ([ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_void_p)], ctypes.c_int),
            "cppe_ledger_close": ([ctypes.c_void_p], None),
            "cppe_ledger_count": ([ctypes.c_void_p, ctypes.POINTER(ctypes.c_size_t)], ctypes.c_int),
            "cppe_ledger_read": ([ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_char), ctypes.c_size_t,
                                  ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_int64)], ctypes.c_int),
        }
        for name, (arguments, result) in signatures.items():
            function = getattr(self._dll, name)
            function.argtypes = arguments
            function.restype = result
        if self._dll.cppe_ledger_abi_version() != 1:
            raise ValueError("Unsupported native ledger ABI version")
        self._open = self._dll.cppe_ledger_open
        self._close = self._dll.cppe_ledger_close
        self._count = self._dll.cppe_ledger_count
        self._read = self._dll.cppe_ledger_read

    def open(self, data):
        if not isinstance(data, bytes):
            raise TypeError("Ledger input must be bytes; choose text encoding explicitly")
        # Allocate the Python owner/lock before native allocation. If the foreign
        # call or subsequent status handling raises, this owner still releases it.
        owned = Ledger(self)
        _check(self._open(data if data else None, len(data), ctypes.byref(owned._handle)))
        return owned


class Ledger:
    def __init__(self, library):
        self._library = library  # retain the DLL for the entire handle lifetime
        self._handle = ctypes.c_void_p()
        self._lock = threading.RLock()

    def _ensure_open(self):
        if not self._handle.value:
            raise ValueError("Ledger is closed")

    def items(self):
        # CDLL calls release the GIL. This lock prevents close while a foreign
        # read is running, including the complete count/read sequence.
        with self._lock:
            self._ensure_open()
            count = ctypes.c_size_t()
            _check(self._library._count(self._handle, ctypes.byref(count)))
            if count.value > 4096:
                raise RuntimeError("Native library violated its account-count contract")
            rows = []
            for index in range(count.value):
                account = ctypes.create_string_buffer(33)
                required = ctypes.c_size_t()
                balance = ctypes.c_int64()
                _check(self._library._read(self._handle, index, account, len(account),
                                          ctypes.byref(required), ctypes.byref(balance)))
                if not 1 <= required.value <= len(account):
                    raise RuntimeError("Native library violated its output-size contract")
                rows.append((account.value.decode("ascii"), balance.value))
            return rows

    def close(self):
        with self._lock:
            if self._handle.value:
                try:
                    self._library._close(self._handle)
                finally:
                    self._handle.value = None

    def __enter__(self):
        with self._lock:
            self._ensure_open()
        return self

    def __exit__(self, *exception):
        self.close()

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass  # context management is the deterministic cleanup path
