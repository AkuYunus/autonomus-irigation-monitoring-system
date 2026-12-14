import type { MetadataRoute } from "next";

export default function manifest(): MetadataRoute.Manifest {
  return {
    name: "Smart Irrigation",
    short_name: "Irrigation",
    description: "Pantau kelembapan tanah dan kendalikan pompa irigasi.",
    id: "/",
    start_url: "/",
    scope: "/",
    display: "standalone",
    orientation: "portrait",
    background_color: "#101C2D",
    theme_color: "#101C2D",
    lang: "id",
    icons: [
      { src: "/icons/icon-192.png", sizes: "192x192", type: "image/png", purpose: "any" },
      { src: "/icons/icon-512.png", sizes: "512x512", type: "image/png", purpose: "any" },
      { src: "/icons/maskable-512.png", sizes: "512x512", type: "image/png", purpose: "maskable" },
    ],
    shortcuts: [
      { name: "Devices", url: "/devices", icons: [{ src: "/icons/icon-192.png", sizes: "192x192" }] },
      { name: "Configuration", url: "/settings", icons: [{ src: "/icons/icon-192.png", sizes: "192x192" }] },
    ],
  };
}
