import com.android.ide.common.rendering.api.*;
import com.android.resources.*;
import javax.imageio.ImageIO;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import org.kxml2.io.KXmlParser;

/** Stock Android View inflation in desktop Layoutlib; never loads APK code. */
final class RenderFixture {
    static ResourceNamespace NS;
    static final class Xml extends KXmlParser implements ILayoutPullParser {
        Xml(Reader source) throws Exception {
            setFeature(FEATURE_PROCESS_NAMESPACES, true);
            setInput(source);
        }
        public Object getViewCookie() {
            if(getAttributeCount()<0)return null;
            String id=getAttributeValue("http://schemas.android.com/apk/res/android","id");
            return id!=null&&id.matches("@\\+id/[a-z0-9_]{1,64}")?id.substring(5):null;
        }
        public ResourceNamespace getLayoutNamespace() { return NS; }
    }
    static final class Callback extends LayoutlibCallback {
        public org.xmlpull.v1.XmlPullParser createXmlParser() { return new KXmlParser(); }
        public org.xmlpull.v1.XmlPullParser createXmlParserForFile(String name) {
            try {
                Path file=Path.of(name).toRealPath(), root=Path.of("platform-layout/res").toRealPath();
                if(!file.startsWith(root)||!file.getFileName().toString().endsWith(".xml")||Files.size(file)>1024*1024) return null;
                return new Xml(new StringReader(Files.readString(file)));
            } catch(Exception failure) { return null; }
        }
        public org.xmlpull.v1.XmlPullParser createXmlParserForPsiFile(String ignored) { return null; }
        final Map<ResourceReference,Integer> ids=new HashMap<>();
        final Map<Integer,ResourceReference> refs=new HashMap<>();
        public Object loadView(String n,Class[] types,Object[] args) throws ClassNotFoundException { throw new ClassNotFoundException(n); }
        public ILayoutPullParser getParser(ResourceValue v) { return null; }
        public ResourceReference resolveResourceId(int id) { return refs.get(id); }
        public int getOrGenerateResourceId(ResourceReference ref) { return ids.computeIfAbsent(ref, r->{int id=0x7f020000+ids.size();refs.put(id,r);return id;}); }
        public AdapterBinding getAdapterBinding(Object v,Map<String,String> args) { return null; }
        public ActionBarCallback getActionBarCallback() { return new ActionBarCallback(); }
        public String getApplicationId() { return NS.getPackageName(); }
        public String getResourcePackage() { return NS.getPackageName(); }
    }
    static java.util.List<String> render(com.android.layoutlib.bridge.Bridge bridge, ILayoutLog log, Path xml, Path output, RenderResources resources) throws Exception {
        try (Reader reader=Files.newBufferedReader(xml)) {
            HardwareConfig hw = new HardwareConfig(400,240,Density.MEDIUM,160,160, ScreenSize.NORMAL, ScreenOrientation.PORTRAIT, ScreenRound.NOTROUND,false);
            SessionParams params = new SessionParams(new Xml(reader),SessionParams.RenderingMode.NORMAL,new Object(),hw,resources,new Callback(),23,28,log);
            params.setForceNoDecor();
            RenderSession s = bridge.createSession(params);
            try {
                if (!s.getResult().isSuccess() || s.getImage()==null) {
                    Result r=s.getResult(); throw new IllegalStateException(r.getStatus()+": "+r.getErrorMessage(),r.getException());
                }
                if(!ImageIO.write(s.getImage(),"png",output.toFile())) throw new IOException("PNG output not available");
                java.util.List<String> targets=new java.util.ArrayList<>();
                for(ViewInfo v:s.getRootViews()) check(v,0,0,targets);
                return targets;
            } finally { s.dispose(); }
        }
    }
    static void check(ViewInfo i,int px,int py,java.util.List<String> targets) {
        final int l=px+i.getLeft(), t=py+i.getTop(), r=px+i.getRight(), b=py+i.getBottom();
        if(i.getCookie() instanceof String id && i.getClassName().equals("android.widget.Button"))
            targets.add("HIT "+id+" "+l+" "+t+" "+r+" "+b);
        for(ViewInfo child:i.getChildren()) check(child,l,t,targets);
    }
}
