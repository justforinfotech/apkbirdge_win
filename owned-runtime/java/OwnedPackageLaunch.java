import java.io.IOException;
import java.nio.file.*;
import java.util.Comparator;
import java.util.concurrent.TimeUnit;
import javax.swing.JOptionPane;

/** Private owned APK package entry, launched by the Win32 file picker. */
public final class OwnedPackageLaunch {
 static final Path BASE=Path.of(".").toAbsolutePath().normalize();
 static void error(String failure){
  if(Boolean.getBoolean("apkbridge.bench.noDialog"))return;
  try{
   var f=java.awt.Font.createFont(java.awt.Font.TRUETYPE_FONT,BASE.resolve("win-runtime/data/fonts/Roboto-Regular.ttf").toFile()).deriveFont(14f);
   var message=new javax.swing.JLabel(failure);message.setFont(f);
   var close=new javax.swing.JButton("Close");close.setFont(f);
   var pane=new JOptionPane(message,JOptionPane.ERROR_MESSAGE,JOptionPane.DEFAULT_OPTION,null,new Object[]{close},close);
   var dialog=pane.createDialog(null,"APKBridge private test");close.addActionListener(e->dialog.dispose());
   dialog.getRootPane().setDefaultButton(close);dialog.setVisible(true);dialog.dispose();
  }catch(Exception e){JOptionPane.showMessageDialog(null,failure,"APKBridge private test",JOptionPane.ERROR_MESSAGE);}
 }
 static void remove(Path path){
  if(path==null)return;
  try(var paths=Files.walk(path)){for(var p:paths.sorted(Comparator.reverseOrder()).toList())Files.deleteIfExists(p);}
  catch(IOException e){System.err.println("Could not remove private staging directory");}
 }
 public static void main(String[] args) throws Exception {
  if(args.length!=1)System.exit(2);
  final Path work=Files.createTempDirectory("apkbridge-owned-");
  // Register cleanup before starting any subprocesses. No APK file is passed to the engine.
  Runtime.getRuntime().addShutdownHook(new Thread(()->remove(work)));
  Process prep=null;String failure="The private package could not verify this file.";int code=4;
  try{
   prep=new ProcessBuilder(BASE.resolve("python/python.exe").toString(),"-I","-B",BASE.resolve("prep/prepare_owned_win.py").toString(),
    Path.of(args[args.length-1]).toAbsolutePath().toString(),work.toString(),BASE.resolve("jre/bin/java.exe").toString(),BASE.resolve("app")+java.io.File.pathSeparator+BASE.resolve("verifier/apksig-8.7.3.jar"))
    .redirectOutput(ProcessBuilder.Redirect.DISCARD).redirectError(ProcessBuilder.Redirect.DISCARD).start();
   if(!prep.waitFor(20,TimeUnit.SECONDS)){failure="The owned APK check timed out. No worker was started.";throw new IOException("timeout");}
   if(prep.exitValue()!=0){failure=prep.exitValue()==3?"This private build accepts only the two signed project-owned test APKs. No worker was started.":failure;throw new IOException("verification");}
   // Keep admission and the stage directories private to this launch.
   OwnedWindowsShell.openSelected(work);
   return;
  }catch(Exception e){if(e instanceof OwnedWindowsShell.Unavailable)failure="The restricted Windows worker could not start. No APK UI was displayed.";
   error(failure);
   System.err.println(failure);
  }finally{if(prep!=null&&prep.isAlive()){prep.destroyForcibly();prep.waitFor(2,TimeUnit.SECONDS);}}
  System.exit(code);
 }
}
