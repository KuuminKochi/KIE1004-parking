#include <format>
#include <iostream>
#include <string>

using namespace std;

enum subquestion {
    A,
    B,
    C,
    D,
    E,
};

void q1(subquestion sub) {
    switch (sub) {
    case A:
        cout << "WX " << "YZ";
        break;
    case B:
        cout << "W" << "X" << " " << "YZ";
        break;
    case C:
        cout << "WX ";
        cout << "YZ";
        break;
    default:
        break;
    }
}

void q2(subquestion sub) {
    //  Line 1  - /* Now you should not forget your glasses */
    //  Line 2  - #include <iostream>
    //            using namespace std;
    //  Line 4  - int main()
    //  Line 6  - cout << "If this text";
    //  Line 7  - cout << " appears on your display, ";
    //  Line 8  - cout << endl;
    //  Line 9  - cout << "you can pat yourself on "
    //  Line 10 - << " the back!" << endl;
    //  Line 12 - }
}

void q3(subquestion sub) {
    // a  invalid, 2.5 is not an integer  ->  int a(2);  or  double a(2.5);
    // b  valid, b holds 63 (ASCII code of '?')
    // c  valid
    // d  valid where int is 32 bits
    //    (invalid where int is 16 bits, max 32767  ->  long big = 40000;)
    // e  valid
}

void q4(subquestion sub) {
    // a  3 2
    // b  5
    // c  y = 3
    // d  2\3
    // e  2
    //    3
}

void q5(subquestion sub) {
    cout << "  CCC   +      +  " << endl;
    cout << " C      +      +  " << endl;
    cout << "C     +++++  +++++" << endl;
    cout << " C      +      +  " << endl;
    cout << "  CCC   +      +  " << endl;
}

void q6(subquestion sub) {
    switch (sub) {
    case A:
        // eight output statements
        cout << "* * * * * * * *" << endl;
        cout << " * * * * * * * *" << endl;
        cout << "* * * * * * * *" << endl;
        cout << " * * * * * * * *" << endl;
        cout << "* * * * * * * *" << endl;
        cout << " * * * * * * * *" << endl;
        cout << "* * * * * * * *" << endl;
        cout << " * * * * * * * *" << endl;
        break;
    case B:
        // as few statements as possible
        cout << "* * * * * * * *\n * * * * * * * *\n"
                "* * * * * * * *\n * * * * * * * *\n"
                "* * * * * * * *\n * * * * * * * *\n"
                "* * * * * * * *\n * * * * * * * *\n";
        break;
    default:
        break;
    }
}

void q7() {
    string stu_id;
    string name;
    string dob;
    int height;
    int weight;

    cout << "***Welcome to the Department of Electrical Engineering***\n";
    cout << "---------------------------------------------------------\n";
    cout << "Please enter the following details:\n";
    cout << "Student ID: ";
    cin >> stu_id;
    cout << "Name: ";
    getline(cin >> ws, name);
    cout << "Date of Birth: ";
    cin >> dob;
    cout << "Height(cm): ";
    cin >> height;
    cout << "Weight(kg): ";
    cin >> weight;
    cout << endl;
    cout << format("Your name is {} ({}) and you were born on {}.\n"
                   "Your height is {} cm and your weight is {} kg.\n",
                   name,
                   stu_id,
                   dob,
                   height,
                   weight);
}

int main(int argc, char *argv[]) {
    q1(A);
    cout << endl;
    q1(B);
    cout << endl;
    q1(C);
    cout << endl;
    q5(A);
    q6(A);
    q6(B);
    q7();
    return 0;
}
