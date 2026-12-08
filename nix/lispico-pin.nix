rec {
  commit = "52ecc39e1d6ae6918d32257cdaa09b336339bfc2";
  hash = "sha256:09w9wssfldcl1bmvmgip2fdhj0z5whhaf5w5rbnlbygs563yvg4j";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
