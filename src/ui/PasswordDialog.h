#pragma once

#include <QDialog>
#include <QString>

#include <memory>

class QDialogButtonBox;
class QLabel;
class QLineEdit;

namespace ste {

class SecureBuffer;

// Modal dialog for creating or opening an encrypted notebook vault.
// Masks password input with QLineEdit::Password and transfers secrets into SecureBuffer.
class PasswordDialog : public QDialog {
    Q_OBJECT

public:
    enum class Mode {
        Open,
        Create,
    };

    static constexpr int kMinPasswordLength = 4;
    static constexpr int kMaxPasswordLength = 16;

    explicit PasswordDialog(Mode mode, QWidget* parent = nullptr);
    ~PasswordDialog() override;

    Mode mode() const noexcept;
    QString errorText() const;
    void setErrorMessage(const QString& message);
    std::shared_ptr<SecureBuffer> takePassphrase();

public slots:
    void accept() override;
    void reject() override;

private:
    void setupUi();
    void applyDarkStyle();
    void clearInputs();
    void showError(const QString& message);

    Mode m_mode;
    QLineEdit* m_passwordEdit = nullptr;
    QLineEdit* m_confirmEdit = nullptr;
    QLabel* m_errorLabel = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
    std::shared_ptr<SecureBuffer> m_passphrase;
};

} // namespace ste
