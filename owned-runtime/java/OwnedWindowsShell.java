import com.android.layoutlib.bridge.Bridge;
import com.android.ide.common.rendering.api.*;
import java.awt.*;
import java.awt.event.*;
import java.awt.image.BufferedImage;
import java.io.*;
import java.nio.*;
import java.nio.charset.*;
import java.nio.file.*;
import java.util.*;
import java.util.List;
import java.util.concurrent.*;
import javax.imageio.ImageIO;
import javax.swing.*;
import javax.xml.XMLConstants;
import javax.xml.transform.*;
import javax.xml.transform.dom.DOMSource;
import javax.xml.transform.stream.StreamResult;
import org.w3c.dom.*;

/** Standalone Windows JVM window for the two private fixtures, not a distribution. */
public final class OwnedWindowsShell {
 static final String ANDROID="http://schemas.android.com/apk/res/android";
 record State(boolean active,String text) {}
 record Hit(int id,Rectangle rect) {}
 record UiFrame(BufferedImage image,List<Hit> targets,int generation) {}
 static final Path BASE=Path.of(".").toAbsolutePath().normalize();
 final Path work,fixture; final Map<Integer,Path> layouts=new HashMap<>(); final String pkg; final Map<String,Integer> ids=new HashMap<>();
 final Process child; final ExecutorService pipe=Executors.newSingleThreadExecutor(r->{Thread t=new Thread(r);t.setDaemon(true);return t;});
 final Bridge ll=new Bridge(); final ILayoutLog logger=new ILayoutLog(){};
 boolean initialized=false;
 OwnedWindowsShell(Path prepared) throws Exception {
  fixture=prepared.toRealPath();
  var mf=fixture.resolve("manifest.txt");if(Files.size(mf)>8192)throw new IOException("metadata size");
  var meta=Files.readAllLines(mf,StandardCharsets.UTF_8);if(meta.isEmpty()||meta.size()>300)throw new IOException("metadata records");
  pkg=meta.get(0);if(!pkg.matches("[a-z][a-z0-9_]*(\\.[a-z][a-z0-9_]*)+"))throw new IOException("package name");
  for(String line:meta.subList(1,meta.size())){
   String[] p=line.split("=",2);if(p.length!=2)throw new IOException("metadata syntax");
   if(p[0].matches("id:[a-z0-9_]+")){int id=Integer.parseInt(p[1]);if(id<=0||ids.put(p[0].substring(3),id)!=null)throw new IOException("duplicate view");}
   else if(p[0].matches("layout:[0-9]+")&&p[1].matches("[a-z0-9_]+\\.xml")){
     int id=Integer.parseInt(p[0].substring(7));if(id<=0||layouts.put(id,fixture.resolve("layout").resolve(p[1]))!=null)throw new IOException("duplicate layout");}
   else throw new IOException("invalid layout record");
  }
  byte[] program;try(InputStream in=Files.newInputStream(fixture.resolve("program.bin"))){program=in.readNBytes(32769);}
  if(program.length<4||program.length>32768)throw new IOException("program size");
  work=Files.createTempDirectory("apkbridge-private-shell-");
  String target="OwnedSelectedHost-restricted.exe";
  child=new ProcessBuilder(BASE.resolve(target).toString()).redirectError(ProcessBuilder.Redirect.INHERIT).start();
  try {OutputStream out=child.getOutputStream();out.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(program.length).array());out.write(program);out.flush();}
  catch(IOException failure){close();throw failure;}
 }
 byte[] packet() throws Exception {
  Future<byte[]> task=pipe.submit(()->{
    InputStream in=child.getInputStream(); byte[] layout=in.readNBytes(4);if(layout.length!=4)throw new IOException("no layout selection");byte[] h=in.readNBytes(7);
    if(h.length!=7||h[0]!='A'||h[1]!='B'||h[2]!='U'||h[3]!='I'||h[4]!=3)throw new IOException("Worker unavailable or bad frame");
    int n=(h[5]&255)|(h[6]&255)<<8;if(n<5||n>2048)throw new IOException("bad size");
    byte[] b=in.readNBytes(n);if(b.length!=n)throw new IOException("truncated frame");byte[] packet=Arrays.copyOf(layout,layout.length+b.length);System.arraycopy(b,0,packet,layout.length,b.length);return packet;
  });
  try {return task.get(5,TimeUnit.SECONDS);}catch(Exception e){child.destroyForcibly();task.cancel(true);throw e;}
 }
 void initializeRenderer() throws Exception {
  if(initialized)return;
  Path rt=BASE.resolve("win-runtime"), data=rt.resolve("data");Properties props=new Properties();
  try(InputStream in=Files.newInputStream(rt.resolve("build.prop"))){props.load(in);}
  Map<String,String> values=new HashMap<>();for(String k:props.stringPropertyNames())values.put(k,props.getProperty(k));
  if(!ll.init(values,data.resolve("fonts").toFile(),data.resolve("win/lib64").toString(),data.resolve("icu/icudt72l.dat").toString(),new String[]{data.resolve("keyboards/Generic.kcm").toString()},FixtureResources.enums(BASE.resolve("platform-layout/res")),logger))throw new IOException("Android renderer unavailable");
  initialized=true;
 }
 UiFrame frame(int seq) throws Exception {
  ByteBuffer b=ByteBuffer.wrap(packet()).order(ByteOrder.LITTLE_ENDIAN);
  Path layout=layouts.get(b.getInt());if(layout==null)throw new IOException("unknown selected layout");
  if(b.getInt()!=seq)throw new IOException("stale frame");int n=b.get()&255;if(n>16)throw new IOException("view count");Map<Integer,State> states=new HashMap<>();
  for(int k=0;k<n;k++){int id=b.getInt(),active=b.get()&255,len=b.get()&255;if(active>1||len>160||len>b.remaining())throw new IOException("invalid state");
   byte[] text=new byte[len];b.get(text);for(byte c:text)if((c&255)<32)throw new IOException("control text");
   if(states.put(id,new State(active!=0,StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(text)).toString()))!=null)throw new IOException("duplicate id");}
  if(b.hasRemaining())throw new IOException("trailing state");
  var doc=FixtureResources.parser().parse(layout.toFile());var list=doc.getElementsByTagName("*");Map<String,Integer> enabled=new HashMap<>();
  for(int i=0;i<list.getLength();++i){Element e=(Element)list.item(i);String id=e.getAttribute("android:id");if(!id.startsWith("@+id/"))continue;
   String key=id.substring(5);Integer rid=ids.get(key);State s=states.remove(rid);if(s==null)throw new IOException("missing view state");
   if(!s.text().isEmpty())e.setAttribute("android:text",s.text());if(s.active())enabled.put(key,rid);}
  if(!states.isEmpty())throw new IOException("unmapped state");
  Path xml=work.resolve("layout.xml"), png=work.resolve("frame.png");
  var tf=TransformerFactory.newInstance();tf.setFeature(XMLConstants.FEATURE_SECURE_PROCESSING,true);
  tf.newTransformer().transform(new DOMSource(doc),new StreamResult(xml.toFile()));
  initializeRenderer();RenderFixture.NS=ResourceNamespace.fromPackageName(pkg);
  var lines=RenderFixture.render(ll,logger,xml,png,FixtureResources.resolver(BASE.resolve("platform-layout/res"),fixture));List<Hit> buttons=new ArrayList<>();
  for(String line:lines){String[] p=line.split(" ");Integer rid=enabled.remove(p[1]);if(rid==null)continue;
   int x=Integer.parseInt(p[2]),y=Integer.parseInt(p[3]),r=Integer.parseInt(p[4]),d=Integer.parseInt(p[5]);if(x<0||y<0||r>400||d>240||r<=x||d<=y)throw new IOException("invalid hit rectangle");
   buttons.add(new Hit(rid,new Rectangle(x,y,r-x,d-y)));}
  if(!enabled.isEmpty())throw new IOException("missing hit rectangle");
  var image=ImageIO.read(png.toFile());if(image==null||image.getWidth()!=400||image.getHeight()!=240)throw new IOException("invalid pixels");
  return new UiFrame(image,buttons,seq);
 }
 UiFrame click(int rid) throws Exception {
  ByteBuffer b=ByteBuffer.allocate(15).order(ByteOrder.LITTLE_ENDIAN);b.put(new byte[]{'A','B','U','I',2,8,0}).putInt(1).putInt(rid);
  try(OutputStream out=child.getOutputStream()){out.write(b.array());out.flush();}
  UiFrame updated=frame(2);if(!child.waitFor(3,TimeUnit.SECONDS)||child.exitValue()!=0)throw new IOException("worker completion unconfirmed");return updated;
 }
 void close(){child.destroyForcibly();pipe.shutdownNow();try{Files.deleteIfExists(work.resolve("layout.xml"));Files.deleteIfExists(work.resolve("frame.png"));Files.deleteIfExists(work);}catch(IOException ignored){}}
 static final class Unavailable extends IOException {Unavailable(Exception e){super(e);}}
 static void openSelected(Path work) throws Exception { show(new OwnedWindowsShell(work)); }
 static void show(OwnedWindowsShell shell)throws Exception {
  Runtime.getRuntime().addShutdownHook(new Thread(shell::close));
  UiFrame initial;
  try {initial=shell.frame(1);}catch(Exception e){shell.close();throw new Unavailable(e);}
  Font header=Font.createFont(Font.TRUETYPE_FONT,BASE.resolve("win-runtime/data/fonts/Roboto-Regular.ttf").toFile()).deriveFont(13f);
  SwingUtilities.invokeLater(()->{
    JFrame win=new JFrame("APKBridge private Windows shell");win.setDefaultCloseOperation(WindowConstants.EXIT_ON_CLOSE);win.setResizable(false);
    var pane=new JPanel(new BorderLayout());var banner=new JLabel("Restricted owned fixture | Experimental",SwingConstants.CENTER);banner.setFont(header);pane.add(banner,BorderLayout.NORTH);
    var image=new JLabel(new ImageIcon(initial.image()));pane.add(image,BorderLayout.CENTER);
    image.addMouseListener(new MouseAdapter(){boolean used=false;public void mouseClicked(MouseEvent e){
       if(used||e.getButton()!=MouseEvent.BUTTON1)return;
       List<Hit> hits=initial.targets().stream().filter(h->h.rect().contains(e.getPoint())).toList();if(hits.size()!=1)return;
       used=true; new SwingWorker<UiFrame,Void>(){protected UiFrame doInBackground()throws Exception{return shell.click(hits.get(0).id());}
        protected void done(){try{image.setIcon(new ImageIcon(get().image()));System.out.println("Frame 2 presented");}catch(Exception failure){image.setIcon(null);image.setText("Worker failed; no frame accepted");}}}.execute();
    }});
    win.setContentPane(pane);win.pack();win.setLocation(40,40);win.setVisible(true);System.out.println("Frame 1 presented: "+initial.targets());
  });
 }
}
