import com.android.apksig.ApkVerifier;
import java.io.File;
import java.security.MessageDigest;
import java.util.HexFormat;

/** Adapter for separately published open-source apksig. Reads only the verified snapshot. */
public final class OwnedApkSig {
 public static void main(String[] args) throws Exception {
  if(args.length!=1)System.exit(2);
  var result=new ApkVerifier.Builder(new File(args[0])).build().verify();
  if(!result.isVerified()||!result.isVerifiedUsingV2Scheme()||result.getSignerCertificates().size()!=1)System.exit(3);
  System.out.println(HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(result.getSignerCertificates().get(0).getEncoded())));
 }
}
