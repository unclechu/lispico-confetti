rec {
  commit = "5faefc01eeb9df0e4a62bcd7a3cd0dcd532e06b0";
  hash = "sha256:1n1yvr4ah0zb62548qvpiq6m6dzyk9ljk43bzdqxd9skqpr1rz2k";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
