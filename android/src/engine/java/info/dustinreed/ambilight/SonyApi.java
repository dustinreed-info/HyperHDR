package info.dustinreed.ambilight;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.Base64;
import org.json.*;

/** Sony REST reference: https://pro-bravia.sony.net/remote-display-control/rest-api/reference/
 * Only documented loopback services. Never fall back to the mixed or graphics plane. */
final class SonyApi {
    static final int LIMIT=4*1024*1024;
    private static final String METHODS="{\"id\":1,\"method\":\"getMethodTypes\",\"params\":[\"1.0\"],\"version\":\"1.0\"}";
    private static final String VIDEO="{\"id\":2,\"method\":\"getScreenshot\",\"params\":[{\"plane\":\"video\"}],\"version\":\"1.0\"}";
    private static final String INPUT="{\"id\":3,\"method\":\"getPlayingContentInfo\",\"params\":[],\"version\":\"1.0\"}";

    static class Refusal extends IOException {
        Refusal(String why) { super(why); }
    }
    // Only these local descriptions may reach the dashboard or log. Platform exceptions can contain private data.
    static final class Unavailable extends IOException {
        Unavailable(String reason) { super(reason); }
    }
    // Sony lists 15 as Unsupported Operation even when discovery lists the method.
    static final class UnsupportedVideo extends Refusal {
        UnsupportedVideo() { super("Sony does not support this video request (15). Input detected. No picture."); }
    }
    static final class Blocked extends Refusal {
        Blocked() { super("Sony denied this picture. No further images for this input session."); }
    }
    interface Transport { String post(String service,String body,String key) throws IOException; }
    private final Transport transport;
    SonyApi() { this(SonyApi::post); }
    SonyApi(Transport transport) { this.transport=transport; }

    static boolean validKey(String key) {
        return key!=null && key.matches("[!-~]{1,128}");
    }

    private static String post(String service,String body,String key) throws IOException {
        if (!"system".equals(service) && !"avContent".equals(service)) throw new Refusal("Unexpected service.");
        URL endpoint=new URL("http://127.0.0.1/sony/"+service);
        HttpURLConnection c=(HttpURLConnection)endpoint.openConnection(Proxy.NO_PROXY);
        String stage="connecting";
        long start=System.nanoTime();
        try {
            c.setRequestMethod("POST");
            c.setConnectTimeout(1200);
            // Allow a cold TV input service to come online before rejecting it.
            c.setReadTimeout(INPUT.equals(body) ? 8500 : 2300);
            c.setInstanceFollowRedirects(false);
            c.setUseCaches(false);
            c.setDoOutput(true);
            c.setRequestProperty("Content-Type","application/json");
            c.setRequestProperty("Accept-Encoding","identity");
            c.setRequestProperty("Connection","close");
            if (key!=null) c.setRequestProperty("X-Auth-PSK",key);
            byte[] data=body.getBytes(StandardCharsets.US_ASCII);
            c.setFixedLengthStreamingMode(data.length);
            try (OutputStream out=c.getOutputStream()) { out.write(data); }
            stage="waiting for headers";
            int status=c.getResponseCode();
            if (status==503 || status==502 || status==504) throw new Unavailable("HTTP "+status);
            if (status!=200) throw new Refusal("Sony HTTP "+status+". Check IP control authorization.");
            int max=VIDEO.equals(body)?LIMIT:128*1024;
            int size=c.getContentLength();
            if (size>max) throw new Refusal("Oversized Sony response.");
            stage="reading reply";
            try (InputStream in=c.getInputStream()) {
                byte[] block=new byte[8192];
                ByteArrayOutputStream bytes=new ByteArrayOutputStream(size>0?size:8192);
                int n;
                while ((n=in.read(block))!=-1) {
                    if (bytes.size()+n>max) throw new Refusal("Oversized Sony response.");
                    bytes.write(block,0,n);
                }
                return bytes.toString("UTF-8");
            }
        } catch (SocketTimeoutException ex) {
            throw new Unavailable("Timeout "+stage+" after "+((System.nanoTime()-start)/1000000)+" ms");
        } finally { c.disconnect(); }
    }

    private void check(String service,String name) throws IOException,JSONException {
        JSONObject reply=new JSONObject(transport.post(service,METHODS,null));
        if (reply.has("error")) throw new Refusal("Sony rejected method discovery.");
        JSONArray methods=reply.getJSONArray("results");
        for (int i=0;i<methods.length();++i) {
            JSONArray method=methods.getJSONArray(i);
            if (name.equals(method.optString(0)) && "1.0".equals(method.optString(3))) return;
        }
        throw new Refusal("Sony does not advertise "+name+" here.");
    }

    void check() throws IOException,JSONException { check("system","getScreenshot"); }
    void checkInput() throws IOException {
        try { check("avContent","getPlayingContentInfo"); }
        catch (JSONException malformed) { throw new Unavailable("Incomplete Sony input discovery"); }
    }

    // Never include returned program metadata or error descriptions in messages or logs.
    private JSONObject call(String service,String body,String key,int expected) throws IOException,JSONException {
        if (!validKey(key)) throw new Refusal("A valid local key is required.");
        JSONObject reply=new JSONObject(transport.post(service,body,key));
        if (reply.has("id") && !Integer.toString(expected).equals(reply.optString("id"))) throw new Refusal("Mismatched Sony response.");
        if (reply.has("error")) {
            JSONArray errors=reply.optJSONArray("error");
            if (errors==null || errors.length()==0) throw new Refusal("Sony rejected this request.");
            int code=errors.optInt(0,Integer.MIN_VALUE);
            if (body.equals(VIDEO) && code==15) throw new UnsupportedVideo();
            if (body.equals(VIDEO) && code==40007) throw new Blocked();
            if (code==7 || code==40005) throw new Unavailable("Sony error "+code);
            throw new Refusal("Sony returned error "+code+". Check the TV dashboard.");
        }
        return reply.getJSONArray("result").getJSONObject(0);
    }

    // Only missing or incomplete input data is transient. A refusal, mismatched ID
    // or unsupported method remains terminal. Never include the response in diagnostics.
    boolean hdmi2(String key) throws IOException {
        JSONObject source;
        String uri;
        try {
            source=call("avContent",INPUT,key,3);
            uri=source.getString("uri");
        } catch (JSONException malformed) {
            throw new Unavailable("Incomplete Sony input reply");
        }
        String kind=source.optString("source","");
        if (uri.isEmpty()) throw new Unavailable("No input URI");
        // The X90K can return the canonical URI without the redundant source category.
        if ("extInput:hdmi?port=2".equals(uri))
            return kind.isEmpty() || "extInput:hdmi".equals(kind);
        if (uri.startsWith("extInput:hdmi?") && !uri.matches("extInput:hdmi[?]port=[1-4]"))
            throw new Unavailable("Nonstandard HDMI route");
        // This BRAVIA advertises the onn box as a CEC player on port 2 with logical address b.
        // Match the whole URI so neither an audio receiver nor a second port parameter can qualify.
        if (uri.startsWith("extInput:cec?")) {
            if (!kind.isEmpty() && !kind.equals("extInput:cec")) return false;
            if (uri.matches("extInput:cec[?]type=player&port=2(?:&logicalAddr=[48bB])?")) return true;
            if (uri.contains("port=2")) throw new Unavailable("Unrecognized CEC device on HDMI 2");
            return false;
        }
        if (kind.isEmpty() && !uri.startsWith("extInput:"))
            throw new Unavailable("No HDMI route reported");
        return false;
    }

    byte[] video(String key) throws IOException,JSONException {
        String data=call("system",VIDEO,key,2).getString("data");
        if (data.isEmpty() || data.length()>LIMIT) throw new Refusal("No usable Sony image.");
        try { return Base64.getDecoder().decode(data); }
        catch (IllegalArgumentException e) { throw new Refusal("Invalid Sony image encoding."); }
    }
}
