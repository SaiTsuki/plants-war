//@category Export
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import java.io.*;
public class DumpAll extends GhidraScript {
  public void run() throws Exception {
    String out = getScriptArgs()[0];
    DecompInterface d = new DecompInterface();
    d.openProgram(currentProgram);
    PrintWriter w = new PrintWriter(new FileWriter(out));
    FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
    while (it.hasNext() && !monitor.isCancelled()) {
      Function f = it.next();
      if (f.isExternal() || f.isThunk()) continue;
      String n = f.getName(true);
      if (n.startsWith("std::") || n.contains("_Rb_tree") || n.startsWith("__")) continue;
      DecompileResults r = d.decompileFunction(f, 60, monitor);
      w.println("//==== " + n + " @ " + f.getEntryPoint());
      if (r != null && r.getDecompiledFunction() != null) w.println(r.getDecompiledFunction().getC());
    }
    w.close();
  }
}
