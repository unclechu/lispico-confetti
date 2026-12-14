rec {
  commit = "7da68dead49a5154dbe2d43251cf6c71c7180889";
  hash = "sha256:193rmfdyqdjvr4rwr8z6f54ch38pfyn4mb0av2v7p50klb1j9gn7";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
