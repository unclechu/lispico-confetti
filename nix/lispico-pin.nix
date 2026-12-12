rec {
  commit = "a1270be759ab2aa1bf976c4fcb86cbc5072bbfb3";
  hash = "sha256:1cfqqdf51h5fh2zdvqf3vc029saf1vklwd533ppcpjvwiq7fw22g";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
