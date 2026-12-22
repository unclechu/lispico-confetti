rec {
  commit = "91a6487e05eb4672a36220d0f5688b46abdcb8b8";
  hash = "sha256:0728iagbpapykxdf5fxffl6n5n873k9qnjpr5x5knbnfqj085cgc";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
