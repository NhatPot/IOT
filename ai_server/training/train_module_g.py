"""Train only Module G: Isolation Forest anomaly detection."""

try:
    from .train_all import ensure_dirs, make_ds2_features, train_module_g
except ImportError:  # Allow direct execution from the repository root.
    from train_all import ensure_dirs, make_ds2_features, train_module_g


if __name__ == "__main__":
    ensure_dirs()
    train_module_g(make_ds2_features())
    print("Module G training complete")

