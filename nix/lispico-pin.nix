rec {
  commit = "3cf13bf5ddaefa13a0599b05ec8f0d867430d1dc";
  hash = "sha256:155ga5dc76fc0dv3km4cv59cxjg4kmxwyk0qnx0z8mbx5c6x7pbb";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
