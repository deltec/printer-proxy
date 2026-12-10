# printer-proxy
Transparent Pass-Through Proxy with OpenDrawer Character Injection (ESC/POS) for Buzzer Activation


# Problem Statement
The issue was caused by the Lightspeed K-Series POS system failing to send the ESC/POS command required to open the cash drawer after printing a receipt, despite the automatic cash drawer opening option being enabled after every order ticket, as shown in the screenshot.

<img width="1534" height="788" alt="configurationn" src="https://github.com/user-attachments/assets/c98c2c5c-fde6-4b32-af8c-8dd417ed12c3" />

The ultimate goal is to install a buzzer that is triggered by the ESC/POS cash drawer opening command.


# Solution
The solution is to build a lightweight proxy that runs on a simple, low-power device. All print jobs will be routed through this device, where the proxy will forward the original data to the printer while injecting the required ESC/POS cash drawer opening command.

<h3>System Architecture</h3>

<img width="2616" height="160" alt="mermaid-diagram" src="https://github.com/user-attachments/assets/12ce85f7-27e9-4c49-8742-cafbec0e71be" />


<h3>Operational Flow</h3>

1 Lightspeed POS sends the print job.

2 Proxy intercepts the data and injects the ESC/POS cash drawer opening command.

3 Receipt Printer receives the original print data along with the additional command.

4 Buzzer is activated by the cash drawer kick signal.


# Tested Hardware and Environment

Installed and tested on a <b>Raspberry Pi 2</b> running the <b>DietPi</b> operating system.

The printer used for testing is the <b>POS80Gx</b>.

The buzzer used for testing is: Alarm buzzer for 80mm thermal printer pos

<img width="600" height="400" alt="image" src="https://github.com/user-attachments/assets/835e0a6f-e40d-4155-9a83-d621c10abc20" />
<img width="600" height="600" alt="image" src="https://github.com/user-attachments/assets/08ad28b0-7361-4805-ada3-1b2a50f04c56" />
<img width="480" height="381" alt="image" src="https://github.com/user-attachments/assets/c9f9dad4-e0e1-415b-a86b-83daa0b74c3c" />

# Compiling and Configuration

<b>Run this line to compile the the c file on Raspberry Pi 2</b>
gcc -O2 -Wall -Wextra -pthread ./printer-proxy.c -o /usr/local/sbin/printer-proxy

<b>change the permission</b>
chmod 755 /usr/local/sbin/printer-proxy

<b>Change the target IP printer and port then move the file as follow:</b>
move the file printer-proxy.conf into /etc/printer-proxy.conf

<b>change the permission:</b>
chmod 644 /etc/printer-proxy.conf

<b>Setup the service. restart when fail and reboot the system when fail more then 5 times:</b>
move the file printer-proxy.service into /etc/systemd/system/printer-proxy.service

systemctl daemon-reload

systemctl enable printer-proxy

systemctl start printer-proxy










