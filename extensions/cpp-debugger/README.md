# C/C++ Debugger

Install a debugger that provides LLVM `lldb-dap` and put it on PATH. If your install
uses a versioned executable name, set `debuggerPath` in the launch configuration.
Build your C or C++ program with debug symbols using your project's compiler.

Open a C or C++ source file, set a breakpoint, press F5, and select **C/C++ (LLDB)**.
Choose **Launch C/C++ Program**, then select the compiled executable. To save a launch
configuration, use `"type": "lldb-dap"`, `"request": "launch"`, and set `program` to the
executable. See [LLVM's lldb-dap documentation](https://lldb.llvm.org/use/lldbdap.html)
for supported launch options.
