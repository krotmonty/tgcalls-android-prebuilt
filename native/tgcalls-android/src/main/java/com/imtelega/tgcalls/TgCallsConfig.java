package com.imtelega.tgcalls;

import androidx.annotation.Keep;
import androidx.annotation.Nullable;

@Keep
public final class TgCallsConfig {

    @Keep
    public static final class Server {
        public final long id;
        public final String ip;
        public final String ipv6;
        public final int port;
        public final boolean isWebrtc;
        public final boolean isTurn;
        public final boolean isStun;
        public final boolean isTcp;
        @Nullable public final byte[] peerTag;
        @Nullable public final String username;
        @Nullable public final String password;

        public Server(
            long id,
            String ip,
            String ipv6,
            int port,
            boolean isWebrtc,
            boolean isTurn,
            boolean isStun,
            boolean isTcp,
            @Nullable byte[] peerTag,
            @Nullable String username,
            @Nullable String password
        ) {
            this.id = id;
            this.ip = ip != null ? ip : "";
            this.ipv6 = ipv6 != null ? ipv6 : "";
            this.port = port;
            this.isWebrtc = isWebrtc;
            this.isTurn = isTurn;
            this.isStun = isStun;
            this.isTcp = isTcp;
            this.peerTag = peerTag;
            this.username = username != null ? username : "";
            this.password = password != null ? password : "";
        }
    }

    public static final int NET_UNKNOWN = 0;
    public static final int NET_GPRS = 1;
    public static final int NET_EDGE = 2;
    public static final int NET_3G = 3;
    public static final int NET_HSPA = 4;
    public static final int NET_LTE = 5;
    public static final int NET_WIFI = 6;
    public static final int NET_ETHERNET = 7;

    public final String version;
    public final byte[] encryptionKey;
    public final boolean isOutgoing;
    public final boolean allowP2p;
    public final boolean forceTcp;
    public final int maxApiLayer;
    public final int networkType;
    public final boolean enableAec;
    public final boolean enableNs;
    public final boolean enableAgc;
    public final boolean enableHighBitrateVideo;
    public final String customParameters;
    public final String logPath;
    public final String statsLogPath;
    public final String persistentStatePath;
    public final Server[] servers;

    public TgCallsConfig(
        String version,
        byte[] encryptionKey,
        boolean isOutgoing,
        boolean allowP2p,
        boolean forceTcp,
        int maxApiLayer,
        int networkType,
        boolean enableAec,
        boolean enableNs,
        boolean enableAgc,
        boolean enableHighBitrateVideo,
        @Nullable String customParameters,
        @Nullable String logPath,
        @Nullable String statsLogPath,
        @Nullable String persistentStatePath,
        Server[] servers
    ) {
        if (encryptionKey == null || encryptionKey.length != 256) {
            throw new IllegalArgumentException("encryptionKey must be 256 bytes");
        }
        this.version = version != null ? version : "13.0.0";
        this.encryptionKey = encryptionKey;
        this.isOutgoing = isOutgoing;
        this.allowP2p = allowP2p;
        this.forceTcp = forceTcp;
        this.maxApiLayer = maxApiLayer;
        this.networkType = networkType;
        this.enableAec = enableAec;
        this.enableNs = enableNs;
        this.enableAgc = enableAgc;
        this.enableHighBitrateVideo = enableHighBitrateVideo;
        this.customParameters = customParameters != null ? customParameters : "";
        this.logPath = logPath != null ? logPath : "";
        this.statsLogPath = statsLogPath != null ? statsLogPath : "";
        this.persistentStatePath = persistentStatePath != null ? persistentStatePath : "";
        this.servers = servers != null ? servers : new Server[0];
    }
}
