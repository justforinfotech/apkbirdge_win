import com.android.ide.common.rendering.api.*;
import com.android.ide.common.resources.*;
import com.android.resources.*;
import java.nio.file.*;
import java.util.*;
import javax.xml.parsers.*;
import org.w3c.dom.*;

/** Only trusted artifacts and private owned fixture resources, fixed mdpi profile. */
final class FixtureResources {
    static DocumentBuilder parser() throws Exception {
        DocumentBuilderFactory f=DocumentBuilderFactory.newInstance();
        f.setFeature("http://apache.org/xml/features/disallow-doctype-decl", true);
        f.setExpandEntityReferences(false);
        return f.newDocumentBuilder();
    }
    static List<Element> children(Node node) {
        List<Element> list=new ArrayList<>();
        for(Node e=node.getFirstChild();e!=null;e=e.getNextSibling()) if(e instanceof Element el) list.add(el);
        return list;
    }
    static Map<ResourceType,ResourceValueMap> read(Path dir,ResourceNamespace ns) throws Exception {
        var types=new EnumMap<ResourceType,ResourceValueMap>(ResourceType.class);
        var xml=parser();
        try(var dirs=Files.list(dir)) {
            for(Path folder:dirs.sorted().toList()) {
                String name=folder.getFileName().toString();
                if(!Files.isDirectory(folder)) continue;
                if(name.equals("values")) {
                    try(var files=Files.list(folder)) {
                        for(Path p:files.filter(x -> x.toString().endsWith(".xml")).sorted().toList()) {
                            for(Element e:children(xml.parse(p.toFile()).getDocumentElement())) {
                                String tag=e.getTagName(), key=e.getAttribute("name");
                                if (key.isEmpty()||List.of("java-symbol","public","declare-styleable","overlayable").contains(tag)) continue;
                                ResourceType type=ResourceType.fromXmlTag(e);
                                if(type==null) continue;
                                ResourceValue value;
                                if(type==ResourceType.STYLE) {
                                    String parent=e.getAttribute("parent");
                                    var style=new StyleResourceValueImpl(ns,key,parent.isEmpty()?null:parent,null);
                                    for(Element item:children(e)) {
                                        if(!item.getTagName().equals("item") || item.getAttribute("name").isEmpty()) continue;
                                        style.addItem(new StyleItemResourceValueImpl(ns,item.getAttribute("name"),item.getTextContent().trim(),null));
                                    }
                                    value=style;
                                } else value=new ResourceValueImpl(ns,type,key,e.getTextContent().trim());
                                types.computeIfAbsent(type,k->ResourceValueMap.create()).put(value);
                            }
                        }
                    }
                } else {
                    boolean mdpi=name.endsWith("-mdpi");
                    boolean anydpi=name.endsWith("-anydpi");
                    String typeName=mdpi?name.substring(0,name.length()-5):anydpi?name.substring(0,name.length()-7):name;
                    if(typeName.contains("-")) continue;
                    ResourceType type=ResourceType.fromClassName(typeName);
                    if(type==null) continue;
                    try(var files=Files.list(folder)) {
                        for(Path p:files.filter(Files::isRegularFile).sorted().toList()) {
                            String base=p.getFileName().toString(); int dot=base.indexOf('.');
                            if(dot<1) continue;
                            var ref=new ResourceReference(ns,type,base.substring(0,dot));
                            var value=new DensityBasedResourceValueImpl(ref,p.toAbsolutePath().toString(),anydpi?Density.ANYDPI:Density.MEDIUM);
                            types.computeIfAbsent(type,k->ResourceValueMap.create()).put(value);
                        }
                    }
                }
            }
        }
        return types;
    }
    static ResourceResolver resolver(Path framework,Path owned) throws Exception {
        return ResourceResolver.create(Map.of(ResourceNamespace.ANDROID,read(framework,ResourceNamespace.ANDROID),
            RenderFixture.NS,read(owned,RenderFixture.NS)),ResourceReference.style(ResourceNamespace.ANDROID,"Theme.Material.Light.NoActionBar"));
    }
    static Map<String,Map<String,Integer>> enums(Path res) throws Exception {
        Map<String,Map<String,Integer>> out=new HashMap<>();
        for(Element e:children(parser().parse(res.resolve("values/attrs.xml").toFile()).getDocumentElement())) {
            if(e.getTagName().equals("attr")) addEnums(e,out);
            if(e.getTagName().equals("declare-styleable")) for(Element a:children(e)) if(a.getTagName().equals("attr")) addEnums(a,out);
        }
        return out;
    }
    static void addEnums(Element attr,Map<String,Map<String,Integer>> out) {
        String name=attr.getAttribute("name");
        for(Element e:children(attr)) if(List.of("flag","enum").contains(e.getTagName())) {
            long v=Long.decode(e.getAttribute("value"));
            out.computeIfAbsent(name,k->new HashMap<>()).put(e.getAttribute("name"),(int)v);
        }
    }
}
