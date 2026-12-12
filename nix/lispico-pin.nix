rec {
  commit = "40d3845f1b12d98c7fba91cd076801a084ff25f8";
  hash = "sha256:0zj8syr8blxzmafpjil64zy36hanhmaaq0gximgcvln7jc32hijn";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
